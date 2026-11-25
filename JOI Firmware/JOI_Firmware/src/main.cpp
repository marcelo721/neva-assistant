#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <ArduinoOTA.h>
#include <PubSubClient.h>
#include <driver/i2s.h>
#include <freertos/FreeRTOS.h>
#include <freertos/stream_buffer.h>
#include <stdarg.h>
#include <math.h>
#include <time.h>
#include <algorithm>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include "data/frame_001.h"
#include "data/frame_003.h"
#include "data/frame_004.h"
#include "data/frame_006.h"
#include "data/frame_008.h"
#include "data/frame_010.h"
#include "data/frame_012.h"
#include "data/frame_014.h"
#include "data/frame_016.h"
#include "data/frame_018.h"
#define DEBUG_LOG 1

constexpr int      SAMPLE_RATE  = 16000;

// Frame de áudio (20 ms)
constexpr size_t   FRAME_SAMPLES = 320;
constexpr size_t   FRAME_BYTES   = FRAME_SAMPLES * sizeof(int16_t);

constexpr uint32_t MIC_WARMUP_SAMPLES = SAMPLE_RATE / 25;          // 40 ms (descartados e usados p/ aquecer filtros)

// Segurança: se o servidor nunca avisar o fim da escuta, o ESP32 desiste sozinho.
constexpr uint32_t UTTERANCE_MAX_MS = 30000;

// ---------------------------------------------------------------------------
// CONVERSA CONTÍNUA
// Depois da wake word, a assistente continua ouvindo após cada resposta (TTS).
// Se o usuário ficar em silêncio, ela volta a exigir a wake word.
// ---------------------------------------------------------------------------
constexpr uint32_t POST_TTS_SETTLE_MS = 600;     // espera após o TTS acabar (eco/reverberação da sala morrem)
constexpr uint32_t REPLY_WAIT_MAX_MS  = 30000;   // máx. esperando a resposta (STT+backend+TTS) antes de desistir
constexpr uint8_t  MAX_NOISE_DROPS    = 2;       // fala descartada pelo servidor (ruído) N vezes seguidas -> encerra
constexpr bool     FOLLOWUP_BEEP      = true;    // bip "pode falar" também nas continuações
constexpr bool     SLEEP_BEEP         = true;    // bip descendente quando volta a exigir a wake word

// ---------------------------------------------------------------------------
// PROCESSAMENTO DO MICROFONE
//   passa-alta (DC + biquad 2ª ordem) -> redução de ruído espectral -> AGC -> limiter suave
// ---------------------------------------------------------------------------
// Redução de ruído (subtração espectral com Wiener suavizado, FFT 256 / hop 128)
constexpr bool  NS_IN_UTTERANCE = true;    // aplica na fala enviada ao STT
constexpr bool  NS_IN_WAKE_MODE = true;    // aplica também no áudio enviado ao openWakeWord
                                           // (se a wake word falhar mais, ponha false)
constexpr float NS_OVERSUB      = 2.0f;    // agressividade: 1.5 suave | 2.0 padrão | 3.0 forte (mais artefatos)
constexpr float NS_FLOOR        = 0.15f;   // ganho mínimo (0.15 = -16 dB). Menor = mais silêncio, mais "robótico"
constexpr float NS_NOISE_LAMBDA = 0.97f;   // suavização da estimativa de ruído (por 8 ms)
constexpr float NS_SPEECH_THR   = 4.0f;    // bin com potência > 4x o ruído é "fala": não atualiza o ruído
constexpr float NS_NOISE_RISE   = 1.003f;  // aprende ruído novo/mais alto (~+45%/s)
constexpr float NS_GAIN_ATTACK  = 0.80f;   // ganho sobe rápido (não corta começo das palavras)
constexpr float NS_GAIN_RELEASE = 0.30f;   // ganho desce mais devagar (não corta o fim das palavras)
constexpr uint16_t NS_INIT_HOPS = 16;      // ~130 ms aprendendo o ruído na primeira vez

// Passa-alta
constexpr float HP_FREQ_HZ = 120.0f;       // corta rumble / vento / vibração

// AGC (ganho automático do microfone)
constexpr float AGC_TARGET_RMS  = 3000.0f;   // nível alvo (RMS) do áudio enviado
constexpr float AGC_MIN_GAIN    = 1.0f;
constexpr float AGC_MAX_GAIN    = 30.0f;
constexpr float AGC_INIT_GAIN   = 10.0f;
constexpr float AGC_MIN_SIGNAL  = 100.0f;    // RMS (antes do ganho) abaixo disso = silêncio/ruído: não mexe no ganho
constexpr float AGC_ATTACK      = 0.30f;     // reduz o ganho rápido quando está alto
constexpr float AGC_RELEASE     = 0.02f;     // sobe o ganho devagar (~1 s)
constexpr float AGC_IDLE_DRIFT  = 0.005f;    // em silêncio o ganho volta devagar ao inicial
constexpr float LIMITER_LEVEL   = 30000.0f;
constexpr float LIMITER_KNEE    = 22000.0f;  // acima disso o sinal é comprimido suavemente (sem clipping áspero)

// Estimador do ruído ambiente pós-NS (RMS). Cai rápido, sobe devagar.
constexpr float NOISE_FALL        = 0.05f;
constexpr float NOISE_RISE_FAST   = 0.01f;
constexpr float NOISE_RISE_SLOW   = 0.0003f;
constexpr float AGC_SPEECH_RATIO  = 2.0f;     // só é "fala" se RMS >= ruído * 2 (AGC só reage a fala)
// Teto de ganho: o ruído ambiente nunca é amplificado acima deste RMS (depois do ganho).
// Como agora o ruído já chega reduzido pelo NS, este teto raramente atua.
constexpr float AGC_NOISE_CEIL_RMS = 600.0f;

// ---------------------------------------------------------------------------
// BIPS
// ---------------------------------------------------------------------------
constexpr float    BEEP_AMPLITUDE = 9000.0f;         // 0..32767 (volume geral dos bips)

// INMP441
#define I2S_MIC_PORT I2S_NUM_0
constexpr int I2S_BCLK_MIC = 27;
constexpr int I2S_LRC_MIC  = 15;
constexpr int I2S_DIN_MIC  = 21;

// MAX98357A
#define I2S_SPEAKER_PORT I2S_NUM_1
constexpr int   I2S_BCLK_SPEAKER = 26;
constexpr int   I2S_LRC_SPEAKER  = 25;
constexpr int   I2S_DIN_SPEAKER  = 22;
constexpr float TTS_PLAYBACK_GAIN = 0.5f;

// BOTÃO (GPIO 32 -> botão -> GND, pull-up interno)
constexpr int BUTTON_PIN = 32;

// LED de status (opcional): coloque o GPIO do LED aqui; -1 = desativado
constexpr int STATUS_LED_PIN = -1;

// SERVIDOR PYTHON (UDP)
const char*        SERVER_IP          = "10.0.0.100";
constexpr uint16_t SERVER_UDP_PORT    = 7000;
constexpr uint16_t LOCAL_UDP_PORT     = 7001;
constexpr size_t   UDP_HEADER_BYTES   = 5;
constexpr size_t   UDP_PACKET_BYTES   = UDP_HEADER_BYTES + FRAME_BYTES;
constexpr uint8_t  MAX_UDP_FAILURES   = 5;

constexpr uint8_t  FLAG_UTTERANCE = 0x01;
constexpr uint8_t  FLAG_MANUAL    = 0x02;
constexpr uint8_t  FLAG_FOLLOWUP  = 0x04;   // continuação da conversa (sem wake word)

// REDE
const char* WIFI_SSID     = "CYBER INFO_PASTORA";
const char* WIFI_PASSWORD = "12345678";

const char* MQTT_SERVER = "10.0.0.100";
const int   MQTT_PORT   = 1883;

// Relógio (NTP) mostrado na barra superior. Brasil (UTC-3, sem horário de verão)
constexpr long GMT_OFFSET_SEC = -3 * 3600;

const char* TOPIC_START        = "joi/1/audio/tts/start";
const char* TOPIC_DATA         = "joi/1/audio/tts/data";
const char* TOPIC_END          = "joi/1/audio/tts/end";
const char* TOPIC_WAKE         = "joi/1/wake/detected";
const char* TOPIC_LISTEN_END   = "joi/1/listen/end";       // payload: ok | no_speech | timeout
const char* TOPIC_LISTEN_DROP  = "joi/1/listen/dropped";   // servidor descartou a fala (ruído/STT vazio/backend falhou)

// OTA  (pio: upload_protocol = espota, upload_port = neva-joi.local, --auth=<senha>)
const char* OTA_HOSTNAME = "neva-joi";
const char* OTA_PASSWORD = "neva1234";                // TROQUE

WiFiClient   espClient;
PubSubClient mqttClient(espClient);

WiFiUDP   udp;
IPAddress serverIp;

// BUFFER DO TTS
constexpr size_t   TTS_STREAM_BYTES   = 64 * 1024;
constexpr size_t   PLAY_CHUNK_BYTES   = 1024;        // 32 ms
constexpr size_t   PREBUFFER_BYTES    = 4 * 1024;    // ~125 ms. Se picotar, suba p/ 6 KB
constexpr uint32_t TTS_TIMEOUT_MS     = 8000;
constexpr uint32_t SEND_TIMEOUT_MS    = 3000;
constexpr uint32_t SPEAKER_STUCK_MS   = 20000;

// DMA do alto-falante: 6 x 256 = 96 ms. Se o TTS começar a picotar, volte para 8 x 512.
constexpr int      SPK_DMA_COUNT      = 6;
constexpr int      SPK_DMA_LEN        = 256;         // em samples
constexpr uint32_t DMA_DRAIN_MS       = (SPK_DMA_COUNT * SPK_DMA_LEN * 1000UL) / SAMPLE_RATE;

StreamBufferHandle_t ttsStream = nullptr;

// ESTADO COMPARTILHADO
SemaphoreHandle_t serialMutex;

volatile bool     rxActive         = false;  // entre START e END do TTS
volatile bool     speakerBusy      = false;  // do START até o fim real da reprodução
volatile bool     flushRequested   = false;
volatile uint32_t lastDataMs       = 0;

volatile bool     wakeRequested    = false;  // setado pelo MQTT ao receber wake word
volatile bool     listeningForWake = false;  // true só enquanto o mic está em modo espera

enum : uint8_t { LISTEN_NONE = 0, LISTEN_OK = 1, LISTEN_FAIL = 2, LISTEN_NO_SPEECH = 3 };
volatile uint8_t  listenEnd        = LISTEN_NONE;   // resultado enviado pelo servidor

// Conversa contínua
volatile bool     conversationActive = false;  // true enquanto a conversa está "aberta" (sem precisar da wake word)
volatile bool     awaitingReply      = false;  // fala enviada; esperando o TTS da resposta
volatile bool     replyDropped       = false;  // servidor avisou que descartou a fala

volatile uint32_t statBytesIn      = 0;
volatile uint32_t statBytesPlayed  = 0;
volatile uint32_t statBytesDropped = 0;
volatile uint32_t statUnderruns    = 0;

// Estado de interface (display + LED)
enum UiState : uint8_t { UI_IDLE, UI_LISTENING, UI_PROCESSING, UI_SPEAKING, UI_ERROR };
volatile uint8_t  uiState   = UI_IDLE;
volatile uint32_t uiUntilMs = 0;                    // validade de PROCESSING / ERROR
constexpr uint32_t UI_PROCESSING_MAX_MS = 30000;    // sem TTS depois disso -> volta a ocioso
constexpr uint32_t UI_ERROR_MS          = 1500;

// Dados para a interface (preenchidos por outras tasks, só lidos pelo display)
volatile float    micLevel     = 0.0f;   // 0..1  nível do microfone já processado
volatile float    ttsLevel     = 0.0f;   // 0..1  nível do áudio que está tocando
volatile float    ambientRms   = 0.0f;   // RMS do ruído ambiente (antes do NS)
volatile bool     wifiUp       = false;
volatile bool     mqttUp       = false;
volatile int      wifiRssi     = -100;
volatile bool     bootReady    = false;  // WiFi + MQTT prontos (ou tempo esgotado)

// OTA
volatile bool otaInProgress = false;
volatile int  otaPercent    = 0;

/* ================= DISPLAY ST7789 ================= */

constexpr int TFT_CS   = 5;
constexpr int TFT_DC   = 2;
constexpr int TFT_RST  = 4;
constexpr int TFT_SCLK = 18;
constexpr int TFT_MOSI = 23;

constexpr int WIDTH  = 240;
constexpr int HEIGHT = 320;

constexpr uint32_t TFT_SPI_HZ = 40000000;
constexpr uint32_t FPS = 6;                          // FPS da animação de fundo
constexpr uint32_t ANIM_FRAME_MS = 1000 / FPS;
constexpr uint32_t HUD_PERIOD_MS = 25;               // a interface (barras, níveis) atualiza ~25 fps

// Layout: [barra superior] [animação] [painel inferior]
// A animação só é desenhada na faixa do meio (as imagens são cortadas em cima/embaixo).
constexpr int TOP_H    = 22;
constexpr int BOTTOM_H = 62;
constexpr int ANIM_Y   = TOP_H;
constexpr int ANIM_H   = HEIGHT - TOP_H - BOTTOM_H;
constexpr int BOTTOM_Y = HEIGHT - BOTTOM_H;

constexpr uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b)
{
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

constexpr uint16_t COL_BG      = 0x0000;
constexpr uint16_t COL_TEXT    = rgb565(235, 238, 245);
constexpr uint16_t COL_MUTED   = rgb565(130, 136, 150);
constexpr uint16_t COL_DIM     = rgb565(48, 52, 62);
constexpr uint16_t COL_GREEN   = rgb565(46, 230, 120);
constexpr uint16_t COL_YELLOW  = rgb565(255, 196, 40);
constexpr uint16_t COL_ORANGE  = rgb565(255, 130, 40);
constexpr uint16_t COL_MAGENTA = rgb565(235, 80, 230);
constexpr uint16_t COL_RED     = rgb565(255, 70, 70);
constexpr uint16_t COL_CYAN    = rgb565(70, 200, 255);

Adafruit_ST7789 tft(TFT_CS, TFT_DC, TFT_RST);

constexpr size_t TOTAL_FRAMES = 10;

const uint16_t* frames[TOTAL_FRAMES] = {
    frame_001, frame_003, frame_004, frame_006,
    frame_008, frame_010, frame_012, frame_014, frame_016, frame_018
};

static GFXcanvas16* topCanvas = nullptr;   // desenhados fora da tela e enviados de uma vez (sem flicker)
static GFXcanvas16* botCanvas = nullptr;

void showFrame(const uint16_t* frame)
{
    tft.startWrite();
    tft.setAddrWindow(0, ANIM_Y, WIDTH, ANIM_H);
    tft.writePixels((uint16_t*)(frame + (size_t)ANIM_Y * WIDTH), (uint32_t)WIDTH * ANIM_H);
    tft.endWrite();
}

static void pushCanvas(GFXcanvas16* c, int y)
{
    tft.startWrite();
    tft.setAddrWindow(0, y, WIDTH, c->height());
    tft.writePixels(c->getBuffer(), (uint32_t)WIDTH * c->height());
    tft.endWrite();
}

static void drawCentered(Adafruit_GFX& g, const char* s, int y, uint8_t size, uint16_t color)
{
    const int w = (int)strlen(s) * 6 * size;
    g.setTextSize(size);
    g.setTextColor(color);
    g.setCursor((g.width() - w) / 2, y);
    g.print(s);
}

static uint16_t accentFor(uint8_t state)
{
    switch (state)
    {
    case UI_LISTENING:  return COL_GREEN;
    case UI_PROCESSING: return COL_YELLOW;
    case UI_SPEAKING:   return COL_MAGENTA;
    case UI_ERROR:      return COL_RED;
    default:
        if (!wifiUp) return COL_RED;
        if (!mqttUp) return COL_ORANGE;
        return COL_CYAN;
    }
}

// Barra superior: hora | JOI | WiFi (barras) | MQTT (ponto)
static void drawTopBar(uint32_t t, uint16_t accent)
{
    GFXcanvas16& c = *topCanvas;
    c.fillScreen(COL_BG);

    char buf[8];
    const time_t now = time(nullptr);
    if (now > 1700000000)
    {
        struct tm tmv;
        localtime_r(&now, &tmv);
        snprintf(buf, sizeof(buf), "%02d:%02d", tmv.tm_hour, tmv.tm_min);
        if (((t / 500) % 2) == 1) buf[2] = ' ';          // dois-pontos piscando
    }
    else
    {
        strcpy(buf, "--:--");
    }
    c.setTextSize(2);
    c.setTextColor(COL_TEXT);
    c.setCursor(6, 2);
    c.print(buf);

    c.setTextColor(accent);
    c.setCursor(102, 2);
    c.print("JOI");

    const int rssi = wifiRssi;
    int bars = 0;
    if (wifiUp) bars = (rssi >= -55) ? 4 : (rssi >= -65) ? 3 : (rssi >= -75) ? 2 : 1;
    for (int b = 0; b < 4; b++)
    {
        const int h = 4 + 3 * b;
        const uint16_t col = (b < bars) ? (bars <= 1 ? COL_ORANGE : COL_GREEN) : COL_DIM;
        c.fillRect(186 + b * 6, 17 - h, 4, h, col);
    }

    c.fillCircle(226, 11, 5, mqttUp ? COL_GREEN : COL_RED);

    c.fillRect(0, TOP_H - 2, WIDTH, 2, accent);
}

// Painel inferior: estado + visualizador (nível do mic / ondas da fala / pontos pulsando)
static void drawBottomPanel(uint8_t st, uint32_t t)
{
    GFXcanvas16& c = *botCanvas;
    const uint16_t acc = accentFor(st);

    static float hist[46];
    static float lvlSmooth = 0.0f;
    static float spkSmooth = 0.0f;

    c.fillScreen(COL_BG);
    c.fillRect(0, 0, WIDTH, 2, acc);

    // ---- rótulo ----
    const char* label = "Pronta";
    switch (st)
    {
    case UI_LISTENING:  label = "Ouvindo";      break;
    case UI_PROCESSING: label = "Processando";  break;
    case UI_SPEAKING:   label = "Falando";      break;
    case UI_ERROR:      label = "Nao entendi";  break;
    default:
        label = !wifiUp ? "Sem WiFi" : (!mqttUp ? "Sem MQTT" : "Pronta");
        break;
    }

    const float pulseSpeed = (st == UI_PROCESSING) ? 150.0f : 320.0f;
    const int   r = 5 + (int)lroundf(2.0f * sinf((float)t / pulseSpeed));
    c.fillCircle(16, 17, r, acc);

    c.setTextSize(2);
    c.setTextColor(acc);
    c.setCursor(32, 9);
    c.print(label);

    if (conversationActive)
    {
        c.fillRoundRect(172, 9, 62, 16, 4, COL_DIM);
        c.setTextSize(1);
        c.setTextColor(COL_TEXT);
        c.setCursor(178, 14);
        c.print("CONVERSA");
    }

    // ---- visualizador ----
    const int cy = 45;

    if (st != UI_LISTENING) { memset(hist, 0, sizeof(hist)); lvlSmooth = 0; }
    if (st != UI_SPEAKING)  spkSmooth = 0;

    switch (st)
    {
    case UI_LISTENING:
    {
        lvlSmooth += (micLevel - lvlSmooth) * 0.5f;
        memmove(hist, hist + 1, sizeof(hist) - sizeof(float));
        hist[45] = lvlSmooth;
        for (int i = 0; i < 46; i++)
        {
            const int h = 2 + (int)(hist[i] * 26.0f);
            c.fillRect(5 + i * 5, cy - h / 2, 4, h, (i > 40) ? COL_TEXT : COL_GREEN);
        }
        break;
    }
    case UI_SPEAKING:
    {
        spkSmooth += (sqrtf(ttsLevel) - spkSmooth) * 0.35f;
        for (int i = 0; i < 32; i++)
        {
            const float wob = 0.30f + 0.70f * fabsf(sinf((float)t * 0.007f * (1.0f + (i % 4) * 0.35f) + i * 0.8f));
            const int   h   = 3 + (int)(spkSmooth * 26.0f * wob);
            c.fillRect(8 + i * 7, cy - h / 2, 5, h, COL_MAGENTA);
        }
        break;
    }
    case UI_PROCESSING:
    {
        for (int i = 0; i < 7; i++)
        {
            const float ph = (float)t / 180.0f - i * 0.7f;
            const int   y  = cy + (int)(9.0f * sinf(ph));
            const int   rr = 3 + (int)(2.0f * (0.5f + 0.5f * sinf(ph)));
            c.fillCircle(60 + i * 20, y, rr, COL_YELLOW);
        }
        break;
    }
    case UI_ERROR:
    {
        drawCentered(c, "Tente de novo apos o bip", 38, 1, COL_TEXT);
        break;
    }
    default:   // IDLE
    {
        const char* hint = !wifiUp ? "Reconectando ao WiFi..."
                         : !mqttUp ? "Reconectando ao servidor..."
                                   : "Diga a wake word ou aperte o botao";
        drawCentered(c, hint, 32, 1, COL_TEXT);

        // Ruído ambiente (antes da redução de ruído). Ajuste 80 / 250 / 500 se precisar.
        const float amb = ambientRms;
        const float lvl = std::min(1.0f, amb / 500.0f);
        const uint16_t col = (amb < 80.0f) ? COL_GREEN : (amb < 250.0f ? COL_YELLOW : COL_RED);
        const char*    txt = (amb < 80.0f) ? "baixo" : (amb < 250.0f ? "medio" : "alto");

        c.setTextSize(1);
        c.setTextColor(COL_MUTED);
        c.setCursor(8, 47);
        c.print("Ruido");
        c.drawRoundRect(46, 45, 140, 10, 3, COL_DIM);
        c.fillRoundRect(48, 47, std::max(2, (int)(lvl * 136.0f)), 6, 2, col);
        c.setTextColor(col);
        c.setCursor(194, 47);
        c.print(txt);
        break;
    }
    }
}

// ---- Tela de abertura (enquanto WiFi/MQTT não estão prontos) ----
static bool splashInit = false;

static void drawSplash(uint32_t t)
{
    if (!splashInit)
    {
        tft.fillScreen(COL_BG);
        drawCentered(tft, "JOI", 50, 6, COL_CYAN);
        drawCentered(tft, "Assistente de voz", 112, 2, COL_TEXT);
        tft.drawFastHLine(40, 142, 160, COL_DIM);
        tft.setTextSize(2);
        tft.setTextColor(COL_TEXT);
        tft.setCursor(30, 165); tft.print("WiFi");
        tft.setCursor(30, 195); tft.print("MQTT");
        splashInit = true;
    }

    for (int row = 0; row < 2; row++)
    {
        const int  y  = 165 + row * 30;
        const bool ok = (row == 0) ? wifiUp : mqttUp;
        tft.fillRect(130, y, 90, 16, COL_BG);
        tft.setTextSize(2);
        tft.setCursor(130, y);
        if (ok)
        {
            tft.setTextColor(COL_GREEN);
            tft.print("OK");
        }
        else
        {
            tft.setTextColor(COL_YELLOW);
            tft.print("...");
        }
    }

    tft.fillRect(90, 240, 60, 44, COL_BG);
    const int phase = (int)((t / 90) % 8);
    for (int i = 0; i < 8; i++)
    {
        const float a = (float)i * (float)M_PI / 4.0f;
        const int   k = (i - phase + 8) % 8;                  // 0 = cabeça do giro
        const int   v = 255 - k * 30;
        tft.fillCircle(120 + (int)(15.0f * cosf(a)), 262 + (int)(15.0f * sinf(a)), 3,
                       rgb565(0, (uint8_t)(v * 200 / 255), (uint8_t)v));
    }
}

static int otaDrawnPercent = -1;

static void drawOtaScreen(int percent)
{
    if (otaDrawnPercent < 0)
    {
        tft.fillScreen(ST77XX_BLACK);
        tft.setTextSize(2);
        tft.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
        tft.setCursor(24, 110);
        tft.print("Atualizando...");
        tft.drawRect(20, 150, WIDTH - 40, 20, ST77XX_WHITE);
    }

    if (percent != otaDrawnPercent)
    {
        tft.fillRect(22, 152, (WIDTH - 44) * percent / 100, 16, ST77XX_GREEN);
        tft.setTextSize(2);
        tft.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
        tft.setCursor(96, 185);
        tft.print(percent);
        tft.print("%  ");
        otaDrawnPercent = percent;
    }
}

static void updateStatusLed()
{
    if (STATUS_LED_PIN < 0) return;

    const uint32_t t = millis();
    bool on = false;

    switch (uiState)
    {
    case UI_IDLE:       on = (t % 2000) < 60;      break;   // pisca de leve: "estou vivo"
    case UI_LISTENING:  on = true;                 break;
    case UI_PROCESSING: on = ((t / 250) % 2) == 0; break;
    case UI_SPEAKING:   on = ((t / 120) % 2) == 0; break;
    case UI_ERROR:      on = ((t / 80) % 2) == 0;  break;
    }

    digitalWrite(STATUS_LED_PIN, on ? HIGH : LOW);
}

void displayTask(void* parameter)
{
    topCanvas = new GFXcanvas16(WIDTH, TOP_H);
    botCanvas = new GFXcanvas16(WIDTH, BOTTOM_H);
    if (topCanvas && !topCanvas->getBuffer()) { delete topCanvas; topCanvas = nullptr; }
    if (botCanvas && !botCanvas->getBuffer()) { delete botCanvas; botCanvas = nullptr; }

    size_t   animIdx     = 0;
    uint32_t lastAnimMs  = 0;
    uint32_t lastTopMs   = 0;
    uint8_t  lastTopSt   = 255;
    bool     wasOta      = false;
    bool     splashDone  = false;

    for (;;)
    {
        const uint32_t now = millis();

        if (otaInProgress)
        {
            drawOtaScreen(otaPercent);
            wasOta = true;
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        otaDrawnPercent = -1;

        if (wasOta)                                   // OTA falhou/cancelou: limpa a tela
        {
            tft.fillScreen(COL_BG);
            wasOta = false;
            lastTopSt = 255;
        }

        if (!bootReady)
        {
            drawSplash(now);
            vTaskDelay(pdMS_TO_TICKS(80));
            continue;
        }

        if (!splashDone)
        {
            tft.fillScreen(COL_BG);
            splashInit = false;
            splashDone = true;
            lastTopSt  = 255;
            lastAnimMs = 0;
        }

        // Animação de fundo (6 fps)
        if (now - lastAnimMs >= ANIM_FRAME_MS)
        {
            lastAnimMs = now;
            showFrame(frames[animIdx]);
            animIdx = (animIdx + 1) % TOTAL_FRAMES;
        }

        // Barra superior: 2x por segundo ou quando o estado muda
        const uint8_t st = uiState;
        if (topCanvas && ((now - lastTopMs) >= 500 || st != lastTopSt))
        {
            drawTopBar(now, accentFor(st));
            pushCanvas(topCanvas, 0);
            lastTopMs = now;
            lastTopSt = st;
        }

        // Painel inferior: ~25 fps
        if (botCanvas)
        {
            drawBottomPanel(st, now);
            pushCanvas(botCanvas, BOTTOM_Y);
        }

        updateStatusLed();
        vTaskDelay(pdMS_TO_TICKS(HUD_PERIOD_MS));
    }
}

// LOG SEGURO
static void logMsg(const char* fmt, ...)
{
#if DEBUG_LOG
    if (!serialMutex || xSemaphoreTake(serialMutex, pdMS_TO_TICKS(50)) != pdTRUE) return;

    char buf[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    Serial.println(buf);
    xSemaphoreGive(serialMutex);
#endif
}

// I2S
i2s_config_t i2sMicConfig =
{
    .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX),
    .sample_rate = SAMPLE_RATE,
    .bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT,
    .channel_format = I2S_CHANNEL_FMT_ONLY_LEFT,
    .communication_format = I2S_COMM_FORMAT_I2S_MSB,
    .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
    .dma_buf_count = 8,
    .dma_buf_len = 512,
    .use_apll = false,
    .tx_desc_auto_clear = false,
    .fixed_mclk = 0
};

i2s_pin_config_t i2sMicPins =
{
    .bck_io_num = I2S_BCLK_MIC,
    .ws_io_num = I2S_LRC_MIC,
    .data_out_num = I2S_PIN_NO_CHANGE,
    .data_in_num = I2S_DIN_MIC
};

i2s_config_t i2sSpeakerConfig =
{
    .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX),
    .sample_rate = SAMPLE_RATE,
    .bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT,
    .channel_format = I2S_CHANNEL_FMT_ONLY_LEFT,
    .communication_format = I2S_COMM_FORMAT_I2S_MSB,
    .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
    .dma_buf_count = SPK_DMA_COUNT,
    .dma_buf_len = SPK_DMA_LEN,
    .use_apll = false,
    .tx_desc_auto_clear = true,   // sem dados -> silêncio
    .fixed_mclk = 0
};

i2s_pin_config_t i2sSpeakerPins =
{
    .bck_io_num = I2S_BCLK_SPEAKER,
    .ws_io_num = I2S_LRC_SPEAKER,
    .data_out_num = I2S_DIN_SPEAKER,
    .data_in_num = I2S_PIN_NO_CHANGE
};

static void fatal(const char* msg)
{
    Serial.println(msg);
    while (true) delay(1000);
}

static void setupI2S(i2s_port_t port, const i2s_config_t* cfg,
                     const i2s_pin_config_t* pins, const char* name)
{
    if (i2s_driver_install(port, cfg, 0, NULL) != ESP_OK) fatal("ERRO: driver I2S");
    if (i2s_set_pin(port, pins) != ESP_OK)                fatal("ERRO: pinos I2S");
    i2s_zero_dma_buffer(port);
    Serial.printf("%s: I2S_NUM_%d OK\n", name, (int)port);
}

// ===========================================================================
// REDUÇÃO DE RUÍDO ESPECTRAL (STFT: janela seno 256, hop 128, overlap-add)
//   - estima o espectro do ruído por bin (média recursiva só nos frames "sem fala")
//   - ganho tipo Wiener (subtração de potência) com piso, suavizado no tempo e na frequência
//   - latência extra: 16 ms (irrelevante para fala/wake word)
// ==== NS BEGIN ====
constexpr int NS_FFT  = 256;
constexpr int NS_HOP  = 128;
constexpr int NS_BINS = NS_FFT / 2 + 1;

static float    nsWin[NS_FFT];
static float    nsCos[NS_FFT / 2];
static float    nsSin[NS_FFT / 2];
static uint16_t nsRev[NS_FFT];
static float    nsRe[NS_FFT];
static float    nsIm[NS_FFT];
static float    nsPrev[NS_HOP];
static float    nsOla[NS_HOP];
static float    nsNoise[NS_BINS];
static float    nsPs[NS_BINS];
static float    nsGain[NS_BINS];
static float    nsGainSm[NS_BINS];
static float    nsPend[NS_HOP + FRAME_SAMPLES];
static size_t   nsPendCount = 0;
static float    nsOut[640];
static size_t   nsOutCount  = 0;
static uint16_t nsInitHops  = 0;

static void nsInit()
{
    for (int i = 0; i < NS_FFT; i++)
        nsWin[i] = sinf((float)M_PI * ((float)i + 0.5f) / (float)NS_FFT);

    for (int k = 0; k < NS_FFT / 2; k++)
    {
        nsCos[k] = cosf(2.0f * (float)M_PI * (float)k / (float)NS_FFT);
        nsSin[k] = sinf(2.0f * (float)M_PI * (float)k / (float)NS_FFT);
    }

    for (int i = 0; i < NS_FFT; i++)
    {
        int r = 0;
        for (int b = 0; b < 8; b++) if (i & (1 << b)) r |= 1 << (7 - b);
        nsRev[i] = (uint16_t)r;
    }

    for (int k = 0; k < NS_BINS; k++) { nsNoise[k] = 0.0f; nsPs[k] = 0.0f; nsGain[k] = 1.0f; }
    nsInitHops = 0;
}

// Zera só o fluxo de áudio. A estimativa de ruído e os ganhos são mantidos.
static void nsReset()
{
    memset(nsPrev, 0, sizeof(nsPrev));
    memset(nsOla,  0, sizeof(nsOla));
    memset(nsOut,  0, sizeof(nsOut));
    nsPendCount = 0;
    nsOutCount  = NS_HOP;          // 128 amostras de silêncio garantem saída contínua
}

// FFT complex in-place, radix-2 (direta)
static void fft256(float* re, float* im)
{
    for (int i = 0; i < NS_FFT; i++)
    {
        const int j = nsRev[i];
        if (j > i) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); }
    }

    for (int len = 2; len <= NS_FFT; len <<= 1)
    {
        const int half = len >> 1;
        const int step = NS_FFT / len;
        for (int i = 0; i < NS_FFT; i += len)
        {
            for (int k = 0; k < half; k++)
            {
                const float wr =  nsCos[k * step];
                const float wi = -nsSin[k * step];
                const int a = i + k;
                const int b = a + half;
                const float tr = re[b] * wr - im[b] * wi;
                const float ti = re[b] * wi + im[b] * wr;
                re[b] = re[a] - tr;  im[b] = im[a] - ti;
                re[a] += tr;         im[a] += ti;
            }
        }
    }
}

// Processa 128 novas amostras e escreve 128 amostras limpas em out.
static void nsHop(const float* in, float* out)
{
    for (int i = 0; i < NS_HOP; i++)
    {
        nsRe[i]          = nsPrev[i] * nsWin[i];
        nsRe[NS_HOP + i] = in[i]     * nsWin[NS_HOP + i];
    }
    memcpy(nsPrev, in, sizeof(nsPrev));
    memset(nsIm, 0, sizeof(nsIm));

    fft256(nsRe, nsIm);

    const bool learning = (nsInitHops < NS_INIT_HOPS);
    if (learning) nsInitHops++;     // (o ruído é aprendido por média nos primeiros hops)

    for (int k = 0; k < NS_BINS; k++)
    {
        const float P = nsRe[k] * nsRe[k] + nsIm[k] * nsIm[k];

        if (learning)
        {
            nsNoise[k] = (nsNoise[k] * (float)(nsInitHops - 1) + P) / (float)nsInitHops;
            nsPs[k]    = P;
            nsGain[k]  = 1.0f;
            continue;
        }

        nsPs[k] = 0.5f * nsPs[k] + 0.5f * P;

        if (P < NS_SPEECH_THR * nsNoise[k]) nsNoise[k] += (P - nsNoise[k]) * (1.0f - NS_NOISE_LAMBDA);
        else                                nsNoise[k] *= NS_NOISE_RISE;
        if (nsNoise[k] < 1e-3f) nsNoise[k] = 1e-3f;

        const float ratio = NS_OVERSUB * nsNoise[k] / (nsPs[k] + 1e-9f);
        float g = (ratio >= 1.0f) ? NS_FLOOR : std::max(NS_FLOOR, sqrtf(1.0f - ratio));

        const float rate = (g > nsGain[k]) ? NS_GAIN_ATTACK : NS_GAIN_RELEASE;   // tempo
        nsGain[k] += (g - nsGain[k]) * rate;
    }

    if (!learning)
    {
        // suavização em frequência (reduz "ruído musical")
        for (int k = 0; k < NS_BINS; k++)
        {
            const float a = nsGain[k > 0 ? k - 1 : 0];
            const float b = nsGain[k];
            const float c = nsGain[k < NS_BINS - 1 ? k + 1 : NS_BINS - 1];
            nsGainSm[k] = 0.25f * a + 0.5f * b + 0.25f * c;
        }
        nsGainSm[0] = 0.0f;                       // DC fora

        for (int k = 0; k < NS_BINS; k++)
        {
            nsRe[k] *= nsGainSm[k];
            nsIm[k] *= nsGainSm[k];
        }
        for (int k = 1; k < NS_BINS - 1; k++)     // espelho (espectro de sinal real)
        {
            nsRe[NS_FFT - k] *= nsGainSm[k];
            nsIm[NS_FFT - k] *= nsGainSm[k];
        }
    }

    // IFFT via troca de re/im; o resultado temporal fica em nsRe
    fft256(nsIm, nsRe);

    const float invN = 1.0f / (float)NS_FFT;
    for (int i = 0; i < NS_HOP; i++)
    {
        out[i]    = nsOla[i] + nsRe[i] * nsWin[i] * invN;
        nsOla[i]  = nsRe[NS_HOP + i] * nsWin[NS_HOP + i] * invN;
    }
}

// Entra n amostras, sai n amostras (mesmo buffer).
static void nsProcess(float* x, size_t n)
{
    memcpy(nsPend + nsPendCount, x, n * sizeof(float));
    nsPendCount += n;

    size_t off = 0;
    while (nsPendCount - off >= (size_t)NS_HOP)
    {
        nsHop(nsPend + off, nsOut + nsOutCount);
        nsOutCount += NS_HOP;
        off += NS_HOP;
    }
    if (off)
    {
        memmove(nsPend, nsPend + off, (nsPendCount - off) * sizeof(float));
        nsPendCount -= off;
    }

    const size_t take = std::min(n, nsOutCount);
    const size_t pad  = n - take;
    for (size_t i = 0; i < pad; i++) x[i] = 0.0f;
    memcpy(x + pad, nsOut, take * sizeof(float));
    memmove(nsOut, nsOut + take, (nsOutCount - take) * sizeof(float));
    nsOutCount -= take;
}
// ==== NS END ====

// PROCESSAMENTO DO MICROFONE
constexpr float DC_R = 0.995f;

static float dc_x1 = 0, dc_y1 = 0;
static float bq_b0 = 1, bq_b1 = 0, bq_b2 = 0, bq_a1 = 0, bq_a2 = 0;   // passa-alta Butterworth 2ª ordem
static float bq_z1 = 0, bq_z2 = 0;
static float agcGain    = AGC_INIT_GAIN;    // mantido entre gravações (não reinicia)
static float noiseRms   = -1.0f;            // ruído ambiente pós-NS (RMS); <0 = não inicializado
static float ambientEst = -1.0f;            // ruído ambiente pré-NS (para o display)

static int16_t micSamples[FRAME_SAMPLES];
static float   filtered[FRAME_SAMPLES];

static void initDsp()
{
    const float w0    = 2.0f * (float)M_PI * HP_FREQ_HZ / (float)SAMPLE_RATE;
    const float cw    = cosf(w0);
    const float alpha = sinf(w0) / (2.0f * 0.70710678f);
    const float a0    = 1.0f + alpha;

    bq_b0 =  (1.0f + cw) * 0.5f / a0;
    bq_b1 = -(1.0f + cw) / a0;
    bq_b2 =  (1.0f + cw) * 0.5f / a0;
    bq_a1 = -2.0f * cw / a0;
    bq_a2 =  (1.0f - alpha) / a0;

    nsInit();
    nsReset();
}

static inline float removeDC(float x)
{
    float y = x - dc_x1 + DC_R * dc_y1;
    dc_x1 = x;
    dc_y1 = y;
    return y;
}

static inline float highPass(float x)
{
    const float y = bq_b0 * x + bq_z1;
    bq_z1 = bq_b1 * x - bq_a1 * y + bq_z2;
    bq_z2 = bq_b2 * x - bq_a2 * y;
    return y;
}

// Zera os filtros e o fluxo do NS. Ganho do AGC e ruído estimado são mantidos de propósito.
void resetFilters()
{
    dc_x1 = dc_y1 = 0.0f;
    bq_z1 = bq_z2 = 0.0f;
    nsReset();
}

// Limiter suave: linear até o "joelho", depois comprime com tanh (sem clipping áspero)
static inline float softLimit(float v)
{
    const float a = fabsf(v);
    if (a <= LIMITER_KNEE) return v;
    const float range = LIMITER_LEVEL - LIMITER_KNEE;
    const float out   = LIMITER_KNEE + range * tanhf((a - LIMITER_KNEE) / range);
    return (v < 0.0f) ? -out : out;
}

void processAudioBuffer(int16_t* buf, size_t n, bool useNs)
{
    if (n == 0) return;
    if (n > FRAME_SAMPLES) n = FRAME_SAMPLES;

    // 1) filtros + energia
    float sumSq = 0.0f;
    for (size_t i = 0; i < n; i++)
    {
        const float x = highPass(removeDC((float)buf[i]));
        filtered[i] = x;
        sumSq += x * x;
    }
    const float rawRms = sqrtf(sumSq / (float)n);

    // ruído ambiente "de verdade" (antes do NS) só para mostrar no display
    if (ambientEst < 0.0f)            ambientEst = rawRms;
    else if (rawRms < ambientEst)     ambientEst += (rawRms - ambientEst) * 0.05f;
    else                              ambientEst += (rawRms - ambientEst) * 0.002f;
    ambientRms = ambientEst;

    // 2) redução de ruído espectral
    float rms = rawRms;
    if (useNs)
    {
        nsProcess(filtered, n);
        float s2 = 0.0f;
        for (size_t i = 0; i < n; i++) s2 += filtered[i] * filtered[i];
        rms = sqrtf(s2 / (float)n);
    }

    // 3) estimador de ruído pós-NS: cai rápido, sobe devagar (fala quase não o contamina)
    if (noiseRms < 0.0f)                              noiseRms = rms;
    else if (rms <= noiseRms)                         noiseRms += (rms - noiseRms) * NOISE_FALL;
    else if (rms < noiseRms * AGC_SPEECH_RATIO)       noiseRms += (rms - noiseRms) * NOISE_RISE_FAST;
    else                                              noiseRms += (rms - noiseRms) * NOISE_RISE_SLOW;

    // 4) AGC: só reage a "fala"; no resto o ganho fica parado
    const bool speechLike = (rms >= AGC_MIN_SIGNAL) && (rms >= noiseRms * AGC_SPEECH_RATIO);

    float newGain;
    if (speechLike)
    {
        const float desired = std::min(AGC_MAX_GAIN, std::max(AGC_MIN_GAIN, AGC_TARGET_RMS / rms));
        const float k = (desired < agcGain) ? AGC_ATTACK : AGC_RELEASE;
        newGain = agcGain + (desired - agcGain) * k;
    }
    else
    {
        newGain = agcGain + (AGC_INIT_GAIN - agcGain) * AGC_IDLE_DRIFT;
    }

    // 5) teto de ganho: nunca amplifica o ruído de fundo acima de AGC_NOISE_CEIL_RMS
    const float noiseCeil = std::max(AGC_MIN_GAIN, AGC_NOISE_CEIL_RMS / std::max(noiseRms, 1.0f));
    if (newGain > noiseCeil) newGain = noiseCeil;

    // 6) aplica com rampa dentro do frame (sem "degraus") + limiter suave
    for (size_t i = 0; i < n; i++)
    {
        const float g = agcGain + (newGain - agcGain) * ((float)(i + 1) / (float)n);
        buf[i] = (int16_t)softLimit(filtered[i] * g);
    }

    agcGain = newGain;

    // nível para o display (escala em dB: ~40 dB = 0, ~85 dB = 1)
    const float outDb = 20.0f * log10f(rms * newGain + 1.0f);
    micLevel = std::min(1.0f, std::max(0.0f, (outDb - 40.0f) / 45.0f));
}

// Reinicia o I2S, descarta 40 ms e usa esse trecho para "aquecer" os filtros
// (evita um pico no 1º frame que derrubaria o ganho do AGC).
static void flushMic()
{
    i2s_stop(I2S_MIC_PORT);
    i2s_zero_dma_buffer(I2S_MIC_PORT);
    i2s_start(I2S_MIC_PORT);

    uint32_t discarded = 0;
    while (discarded < MIC_WARMUP_SAMPLES)
    {
        size_t br = 0;
        if (i2s_read(I2S_MIC_PORT, micSamples, sizeof(micSamples), &br,
                     pdMS_TO_TICKS(100)) != ESP_OK) break;

        const size_t n = br / sizeof(int16_t);
        for (size_t i = 0; i < n; i++) highPass(removeDC((float)micSamples[i]));
        discarded += n;
    }
}

// Lê exatamente 1 frame (20 ms) do microfone.
static bool readFrame()
{
    uint8_t* dst = reinterpret_cast<uint8_t*>(micSamples);
    size_t total = 0;
    const uint32_t start = millis();

    while (total < FRAME_BYTES)
    {
        size_t br = 0;
        esp_err_t err = i2s_read(I2S_MIC_PORT, dst + total, FRAME_BYTES - total,
                                 &br, pdMS_TO_TICKS(100));
        if (err != ESP_OK) return false;

        total += br;
        if (br == 0 && (millis() - start) > 200) return false;
    }
    return true;
}

// WIFI
void setupWiFi()
{
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);          // modem sleep causa jitter -> picotes no áudio
    WiFi.setAutoReconnect(true);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    Serial.print("Conectando ao WiFi");
    while (WiFi.status() != WL_CONNECTED)
    {
        vTaskDelay(pdMS_TO_TICKS(500));
        Serial.print(".");
    }
    wifiUp   = true;
    wifiRssi = WiFi.RSSI();
    Serial.println();
    Serial.print("WiFi conectado. IP: ");
    Serial.println(WiFi.localIP());
}

// OTA
static void setupOTA()
{
    ArduinoOTA.setHostname(OTA_HOSTNAME);
    ArduinoOTA.setPassword(OTA_PASSWORD);

    ArduinoOTA.onStart([]() {
        otaPercent = 0;
        otaInProgress = true;          // captura e display param de usar a CPU/flash
        listeningForWake = false;
        logMsg("OTA: iniciando atualizacao.");
    });

    ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
        otaPercent = total ? (int)((uint64_t)progress * 100 / total) : 0;
    });

    ArduinoOTA.onEnd([]() {
        otaPercent = 100;
        logMsg("OTA: concluida. Reiniciando.");
    });

    ArduinoOTA.onError([](ota_error_t error) {
        otaInProgress = false;
        logMsg("OTA: erro %u", (unsigned)error);
    });

    ArduinoOTA.begin();
    logMsg("OTA pronto: %s.local", OTA_HOSTNAME);
}

// ===========================================================================
// BIPS (tocados direto no I2S do alto-falante; só quando speakerBusy == false)
//   Cada nota é um "sino" suave: ataque curto, decaimento exponencial, 2º e 3º
//   harmônicos para dar corpo no alto-falante pequeno e fade final até zero.
//   Os bips têm significado musical: subindo = pode falar, descendo = encerrou.
// ===========================================================================
enum BeepType { BEEP_LISTEN, BEEP_DONE, BEEP_ERROR, BEEP_SLEEP, BEEP_BOOT };

static bool i2sWriteAll(const int16_t* buf, size_t n)
{
    const uint8_t* p = (const uint8_t*)buf;
    size_t remaining = n * sizeof(int16_t);
    while (remaining > 0)
    {
        size_t written = 0;
        if (i2s_write(I2S_SPEAKER_PORT, p, remaining, &written, pdMS_TO_TICKS(500)) != ESP_OK
            || written == 0) return false;
        p += written;
        remaining -= written;
    }
    return true;
}

// f0 -> f1: frequência inicial/final (iguais = nota fixa; diferentes = glissando)
// bright: 0 = senoide pura, 1 = timbre mais "metálico"
static bool playNote(float f0, float f1, uint32_t ms, float bright, float amp = 1.0f)
{
    static int16_t buf[256];

    const uint32_t total = (uint32_t)SAMPLE_RATE * ms / 1000;
    const uint32_t atk   = std::max<uint32_t>(1, (uint32_t)SAMPLE_RATE * 3 / 1000);   // 3 ms
    const uint32_t rel   = (uint32_t)SAMPLE_RATE * 8 / 1000;                          // 8 ms
    const float    tau   = (float)total * 0.38f;
    const float    decay = expf(-1.0f / tau);
    const float    twoPi = 2.0f * (float)M_PI;

    float    phase = 0.0f;
    float    env   = 1.0f;
    uint32_t done  = 0;

    while (done < total)
    {
        const size_t n = std::min<uint32_t>(256, total - done);

        for (size_t i = 0; i < n; i++)
        {
            const uint32_t idx  = done + (uint32_t)i;
            const float    f    = f0 + (f1 - f0) * ((float)idx / (float)total);

            float e = env;
            if (idx < atk)              e *= (float)idx / (float)atk;
            if (total - idx < rel)      e *= (float)(total - idx) / (float)rel;
            env *= decay;

            const float s = sinf(phase)
                          + bright * (0.30f * sinf(2.0f * phase) + 0.10f * sinf(3.0f * phase));
            buf[i] = (int16_t)(s * e * amp * BEEP_AMPLITUDE / 1.3f);

            phase += twoPi * f / (float)SAMPLE_RATE;
            if (phase > twoPi) phase -= twoPi;
        }

        if (!i2sWriteAll(buf, n)) return false;
        done += (uint32_t)n;
    }
    return true;
}

static void playBeep(BeepType type)
{
    switch (type)
    {
    case BEEP_LISTEN:                       // sobe uma quinta (A5 -> E6): "pode falar"
        playNote(880.0f,  880.0f,  70, 0.5f);
        playNote(1318.5f, 1318.5f, 100, 0.6f);
        break;
    case BEEP_DONE:                         // "toque" curto e agudo: "entendi, processando"
        playNote(1568.0f, 1568.0f, 90, 0.35f, 0.9f);
        break;
    case BEEP_ERROR:                        // desce e "cai": nada captado / falha
        playNote(494.0f, 494.0f, 110, 0.9f);
        playNote(370.0f, 330.0f, 230, 0.9f);
        break;
    case BEEP_SLEEP:                        // desce uma quinta (E6 -> A5): "conversa encerrada"
        playNote(1318.5f, 1318.5f, 70, 0.5f);
        playNote(880.0f,  880.0f,  130, 0.5f);
        break;
    case BEEP_BOOT:                         // arpejo C-E-G-C: "estou pronta"
        playNote(523.3f,  523.3f,  90, 0.5f);
        playNote(659.3f,  659.3f,  90, 0.5f);
        playNote(784.0f,  784.0f,  90, 0.5f);
        playNote(1046.5f, 1046.5f, 280, 0.6f);
        break;
    }

    // Os bips que antecedem a captura precisam esperar o DMA esvaziar (o mic começa
    // logo em seguida e não pode ouvir o bip). Nos demais não há pressa.
    if (type == BEEP_LISTEN || type == BEEP_BOOT)
        vTaskDelay(pdMS_TO_TICKS(DMA_DRAIN_MS));
}

// AUDIO TASK (core 1, prioridade 3) — reprodução do TTS
enum AudioState { ST_IDLE, ST_BUFFERING, ST_PLAYING };

static void drainStream()
{
    static uint8_t trash[PLAY_CHUNK_BYTES];
    while (xStreamBufferReceive(ttsStream, trash, sizeof(trash), 0) > 0) {}
}

// Aplica o ganho e devolve o RMS do trecho (para a animação do display)
static float applyPlaybackGain(uint8_t* data, size_t bytes)
{
    const size_t samples = bytes / sizeof(int16_t);
    float sumSq = 0.0f;

    for (size_t i = 0; i < samples; i++)
    {
        int16_t sample;
        memcpy(&sample, data + i * sizeof(int16_t), sizeof(sample));

        float amplified = sample * TTS_PLAYBACK_GAIN;
        if (amplified >  32767.0f) amplified =  32767.0f;
        if (amplified < -32768.0f) amplified = -32768.0f;

        sumSq += amplified * amplified;
        sample = (int16_t)amplified;
        memcpy(data + i * sizeof(int16_t), &sample, sizeof(sample));
    }
    return samples ? sqrtf(sumSq / (float)samples) : 0.0f;
}

void audioTask(void* parameter)
{
    static uint8_t chunk[PLAY_CHUNK_BYTES];
    AudioState state = ST_IDLE;
    size_t carry = 0;                 // sobra de 1 byte (alinhamento de 16 bits)

    logMsg("AudioTask iniciada.");

    for (;;)
    {
        if (flushRequested)
        {
            drainStream();
            i2s_zero_dma_buffer(I2S_SPEAKER_PORT);
            carry = 0;
            state = ST_IDLE;
            ttsLevel = 0.0f;
            flushRequested = false;   // ACK
        }

        switch (state)
        {
        case ST_IDLE:
            if (speakerBusy) state = ST_BUFFERING;
            else             vTaskDelay(pdMS_TO_TICKS(10));
            break;

        case ST_BUFFERING:
        {
            const size_t avail = xStreamBufferBytesAvailable(ttsStream);

            if (avail >= PREBUFFER_BYTES || (!rxActive && avail > 0))
            {
                state = ST_PLAYING;
                logMsg("PLAYBACK START (buffer=%u)", (unsigned)avail);
            }
            else if (!rxActive && avail == 0)
            {
                vTaskDelay(pdMS_TO_TICKS(DMA_DRAIN_MS));
                speakerBusy = false;
                state = ST_IDLE;
            }
            else
            {
                if (rxActive && (millis() - lastDataMs) > TTS_TIMEOUT_MS)
                {
                    rxActive = false;
                    logMsg("TTS TIMEOUT");
                }
                vTaskDelay(pdMS_TO_TICKS(5));
            }
            break;
        }

        case ST_PLAYING:
        {
            const size_t got = xStreamBufferReceive(
                ttsStream, chunk + carry, PLAY_CHUNK_BYTES - carry, pdMS_TO_TICKS(40));

            if (got == 0)
            {
                if (!rxActive)
                {
                    vTaskDelay(pdMS_TO_TICKS(DMA_DRAIN_MS));
                    speakerBusy = false;
                    state = ST_IDLE;
                    carry = 0;
                    ttsLevel = 0.0f;
                    logMsg("PLAYBACK END in=%u played=%u dropped=%u underruns=%u",
                           (unsigned)statBytesIn, (unsigned)statBytesPlayed,
                           (unsigned)statBytesDropped, (unsigned)statUnderruns);
                }
                else
                {
                    statUnderruns++;
                    state = ST_BUFFERING;
                }
                break;
            }

            const size_t total  = carry + got;
            const size_t usable = total & ~(size_t)1;
            carry = total - usable;

            if (usable > 0)
            {
                const float rms = applyPlaybackGain(chunk, usable);
                ttsLevel = std::min(1.0f, rms / 8000.0f);
            }

            const uint8_t* p = chunk;
            size_t remaining = usable;

            while (remaining > 0)
            {
                size_t written = 0;
                esp_err_t r = i2s_write(I2S_SPEAKER_PORT, p, remaining,
                                        &written, pdMS_TO_TICKS(500));
                if (r != ESP_OK || written == 0) break;

                p += written;
                remaining -= written;
                statBytesPlayed += written;
            }

            if (carry) chunk[0] = chunk[usable];
            break;
        }
        }
    }
}

// MQTT CALLBACK
void mqttCallback(char* topic, byte* payload, unsigned int length)
{
    if (strcmp(topic, TOPIC_DATA) == 0)
    {
        if (!rxActive || length == 0) return;

        lastDataMs = millis();

        const uint8_t* p = payload;
        size_t left = length;
        const uint32_t deadline = millis() + SEND_TIMEOUT_MS;

        while (left > 0)
        {
            size_t sent = xStreamBufferSend(ttsStream, p, left, pdMS_TO_TICKS(50));
            p += sent;
            left -= sent;

            if (left > 0 && (int32_t)(millis() - deadline) > 0)
            {
                statBytesDropped += left;
                break;
            }
        }

        statBytesIn += (length - left);
        return;
    }

    // ---------------- WAKE WORD ------------------------------
    if (strcmp(topic, TOPIC_WAKE) == 0)
    {
        // Só aceita se o mic está em modo espera (ignora durante escuta/TTS/conversa em andamento)
        if (listeningForWake && !speakerBusy)
        {
            wakeRequested = true;
            logMsg("MQTT WAKE recebido.");
        }
        return;
    }

    // ---------------- FIM DA ESCUTA (servidor) ---------------
    if (strcmp(topic, TOPIC_LISTEN_END) == 0)
    {
        const bool ok       = (length == 2 && memcmp(payload, "ok", 2) == 0);
        const bool noSpeech = (length == 9 && memcmp(payload, "no_speech", 9) == 0);
        listenEnd = ok ? LISTEN_OK : (noSpeech ? LISTEN_NO_SPEECH : LISTEN_FAIL);
        logMsg("MQTT LISTEN END (%s)", ok ? "ok" : (noSpeech ? "no_speech" : "falha"));
        return;
    }

    // ---------------- FALA DESCARTADA (ruído / STT vazio) ----
    if (strcmp(topic, TOPIC_LISTEN_DROP) == 0)
    {
        replyDropped = true;
        logMsg("MQTT LISTEN DROPPED");
        return;
    }

    // ---------------- START ----------------------------------
    if (strcmp(topic, TOPIC_START) == 0)
    {
        logMsg("MQTT TTS START");

        flushRequested = true;
        const uint32_t t0 = millis();
        while (flushRequested && (millis() - t0) < 400) vTaskDelay(1);

        statBytesIn = statBytesPlayed = statBytesDropped = statUnderruns = 0;
        lastDataMs  = millis();
        speakerBusy = true;     // pausa a captura (evita eco)
        rxActive    = true;
        return;
    }

    // ---------------- END ------------------------------------
    if (strcmp(topic, TOPIC_END) == 0)
    {
        logMsg("MQTT TTS END");
        rxActive = false;
        return;
    }
}

// MQTT TASK (core 0)
static bool connectMQTT()
{
    String clientId = "neva-esp32-" + String((uint32_t)ESP.getEfuseMac(), HEX);

    if (!mqttClient.connect(clientId.c_str()))
    {
        logMsg("MQTT falhou, estado=%d", mqttClient.state());
        return false;
    }

    // TCP_NODELAY: envia/recebe pacotes pequenos sem esperar (Nagle), menos latência
    espClient.setNoDelay(true);

    bool ok = mqttClient.subscribe(TOPIC_START)
            & mqttClient.subscribe(TOPIC_DATA)
            & mqttClient.subscribe(TOPIC_END)
            & mqttClient.subscribe(TOPIC_WAKE)
            & mqttClient.subscribe(TOPIC_LISTEN_END)
            & mqttClient.subscribe(TOPIC_LISTEN_DROP);

    logMsg("MQTT conectado, subscribe=%s", ok ? "OK" : "ERRO");
    mqttUp    = true;
    bootReady = true;
    return true;
}

void mqttTask(void* parameter)
{
    const uint32_t bootStartMs = millis();

    setupWiFi();
    configTime(GMT_OFFSET_SEC, 0, "pool.ntp.org", "time.google.com");
    setupOTA();

    mqttClient.setServer(MQTT_SERVER, MQTT_PORT);
    mqttClient.setBufferSize(4096);
    mqttClient.setKeepAlive(30);
    mqttClient.setSocketTimeout(5);
    mqttClient.setCallback(mqttCallback);

    uint32_t lastWifiRetry = 0;
    uint32_t lastMqttTry   = 0;
    uint32_t lastRssiMs    = 0;

    for (;;)
    {
        wifiUp = (WiFi.status() == WL_CONNECTED);

        if (wifiUp && (millis() - lastRssiMs) > 1000)
        {
            lastRssiMs = millis();
            wifiRssi = WiFi.RSSI();
        }

        // Se o MQTT demorar demais, libera a interface mesmo assim
        if (!bootReady && wifiUp && (millis() - bootStartMs) > 15000) bootReady = true;

        if (!wifiUp)
        {
            mqttUp = false;
            if (millis() - lastWifiRetry > 10000)
            {
                lastWifiRetry = millis();
                WiFi.reconnect();
            }
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }

        ArduinoOTA.handle();      // durante uma atualização, bloqueia aqui até terminar

        if (!mqttClient.connected())
        {
            mqttUp = false;
            if (millis() - lastMqttTry > 2000)
            {
                lastMqttTry = millis();
                connectMQTT();
            }
            else
            {
                vTaskDelay(pdMS_TO_TICKS(50));
            }
            continue;
        }
        mqttUp = true;

        mqttClient.loop();

        uint8_t burst = 0;
        while (espClient.available() > 0 && burst++ < 16)
        {
            mqttClient.loop();
        }

        vTaskDelay(1);
    }
}

// UDP (áudio para o servidor Python)
static uint8_t  udpPacket[UDP_PACKET_BYTES];
static uint32_t packetSequence = 0;
static uint8_t  udpFailures    = 0;
static bool     udpReady       = false;

static bool ensureUdp()
{
    if (WiFi.status() != WL_CONNECTED)
    {
        udpReady = false;
        return false;
    }

    if (!udpReady)
    {
        udp.stop();
        udpReady = udp.begin(LOCAL_UDP_PORT);
        logMsg("UDP %s (porta local %u)", udpReady ? "iniciado" : "FALHOU", LOCAL_UDP_PORT);
    }
    return udpReady;
}

static void fillHeader(uint32_t seq, uint8_t flags)
{
    udpPacket[0] = (uint8_t)(seq >> 24);
    udpPacket[1] = (uint8_t)(seq >> 16);
    udpPacket[2] = (uint8_t)(seq >> 8);
    udpPacket[3] = (uint8_t)seq;
    udpPacket[4] = flags;
}

// Envia o frame atual de micSamples.
static bool sendFrameUdp(uint8_t flags)
{
    fillHeader(packetSequence++, flags);
    memcpy(udpPacket + UDP_HEADER_BYTES, micSamples, FRAME_BYTES);

    if (!udp.beginPacket(serverIp, SERVER_UDP_PORT)) return false;

    if (udp.write(udpPacket, UDP_PACKET_BYTES) != UDP_PACKET_BYTES)
    {
        udp.endPacket();
        return false;
    }
    return udp.endPacket() == 1;
}

// Pacote só com cabeçalho: avisa o servidor (botão pressionado / continuação da conversa).
static void sendControlPacket(uint8_t flags)
{
    fillHeader(packetSequence, flags);

    if (!udp.beginPacket(serverIp, SERVER_UDP_PORT)) return;
    udp.write(udpPacket, UDP_HEADER_BYTES);
    udp.endPacket();
}

// CAPTURE TASK (core 1, prioridade 2)
static void waitSpeakerIdle()
{
    while (speakerBusy)
    {
        if ((millis() - lastDataMs) > SPEAKER_STUCK_MS)
        {
            logMsg("[CAPTURE] speakerBusy preso -> liberando.");
            rxActive = false;
            flushRequested = true;
            speakerBusy = false;
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

static inline bool buttonDown() { return digitalRead(BUTTON_PIN) == LOW; }

static void setUi(uint8_t state, uint32_t durationMs = 0)
{
    uiUntilMs = millis() + durationMs;
    uiState   = state;
}

// PROCESSANDO/ERRO expiram sozinhos
static void updateUiTimeouts()
{
    if ((uiState == UI_PROCESSING || uiState == UI_ERROR) &&
        (int32_t)(millis() - uiUntilMs) > 0)
    {
        uiState = UI_IDLE;
    }
}

// Estado da conversa contínua (usado só pela CaptureTask)
static bool     followupPending = false;   // TTS acabou; vai reabrir a escuta em followupAtMs
static uint32_t followupAtMs    = 0;
static uint32_t replyDeadlineMs = 0;
static uint8_t  noiseDrops      = 0;

// Fecha a conversa: a próxima interação exige a wake word de novo.
static void endConversation(bool sleepBeep)
{
    conversationActive = false;
    awaitingReply      = false;
    followupPending    = false;
    noiseDrops         = 0;

    logMsg("Conversa encerrada. Diga a wake word (ou aperte o botao).");

    if (sleepBeep && SLEEP_BEEP && !speakerBusy) playBeep(BEEP_SLEEP);
    setUi(UI_IDLE);
}

// Sequência: bip -> transmite a fala -> bip de resultado.
//   manual   = botão
//   followup = continuação da conversa (sem wake word)
static void handleConversation(bool manual, bool followup)
{
    listeningForWake = false;
    wakeRequested    = false;
    awaitingReply    = false;
    followupPending  = false;

    if (speakerBusy) return;

    conversationActive = true;
    listenEnd    = LISTEN_NONE;
    replyDropped = false;
    setUi(UI_LISTENING);

    if (manual || followup)
    {
        const uint8_t flag = followup ? FLAG_FOLLOWUP : FLAG_MANUAL;
        sendControlPacket(flag);
        vTaskDelay(pdMS_TO_TICKS(10));
        sendControlPacket(flag);             // repete: UDP pode perder
    }

    logMsg(followup ? "Continuacao da conversa. Escutando." : "Ativada! Bip e escuta.");
    if (!followup || FOLLOWUP_BEEP) playBeep(BEEP_LISTEN);   // "pode falar"

    resetFilters();
    flushMic();

    logMsg("Transmitindo a fala...");

    uint8_t  result   = LISTEN_NONE;
    uint8_t  failures = 0;
    const uint32_t startMs = millis();

    while (!speakerBusy)
    {
        if (listenEnd != LISTEN_NONE)
        {
            result = listenEnd;
            break;
        }

        if (millis() - startMs > UTTERANCE_MAX_MS)
        {
            logMsg("Servidor nao avisou o fim da escuta; abortando.");
            result = LISTEN_FAIL;
            break;
        }

        if (!readFrame())
        {
            vTaskDelay(1);
            continue;
        }

        processAudioBuffer(micSamples, FRAME_SAMPLES, NS_IN_UTTERANCE);

        if (sendFrameUdp(FLAG_UTTERANCE)) failures = 0;
        else if (++failures >= 50)
        {
            logMsg("Falha UDP durante a fala; abortando.");
            result = LISTEN_FAIL;
            break;
        }
    }

    if (speakerBusy)                         // TTS começou; não mexe no alto-falante
    {
        awaitingReply = conversationActive;
        return;
    }

    if (result == LISTEN_OK)
    {
        setUi(UI_PROCESSING, UI_PROCESSING_MAX_MS);
        playBeep(BEEP_DONE);
        replyDeadlineMs = millis() + REPLY_WAIT_MAX_MS;
        awaitingReply   = true;              // a CaptureTask espera o TTS e reabre a escuta
    }
    else if (followup && result == LISTEN_NO_SPEECH)
    {
        logMsg("Silencio na continuacao -> volta para a wake word.");
        endConversation(true);
    }
    else
    {
        setUi(UI_ERROR, UI_ERROR_MS);
        playBeep(BEEP_ERROR);
        conversationActive = false;
        awaitingReply      = false;
        followupPending    = false;
        noiseDrops         = 0;
    }
}

void captureTask(void* parameter)
{
    logMsg("[CAPTURE] Pronta. Aguardando wake word (ou botao).");

    bool needFlush  = true;
    bool bootChimed = false;

    for (;;)
    {
        // Atualização OTA em andamento: não mexe em mic/rede
        if (otaInProgress)
        {
            listeningForWake   = false;
            conversationActive = false;
            awaitingReply      = false;
            followupPending    = false;
            needFlush = true;
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }

        // TTS tocando: mic pausado (evita eco e falso positivo)
        if (speakerBusy)
        {
            listeningForWake = false;
            needFlush = true;
            setUi(UI_SPEAKING);
            waitSpeakerIdle();

            // A resposta acabou de tocar: agenda a continuação da conversa.
            // (Se vier outro TTS dentro da janela de espera, o agendamento é refeito.)
            if (conversationActive && (awaitingReply || followupPending))
            {
                awaitingReply   = false;
                followupPending = true;
                followupAtMs    = millis() + POST_TTS_SETTLE_MS;
                noiseDrops      = 0;
            }
            continue;
        }

        // Acorde de inicialização (uma vez, quando WiFi/MQTT ficam prontos)
        if (!bootChimed && bootReady)
        {
            bootChimed = true;
            listeningForWake = false;
            playBeep(BEEP_BOOT);
            needFlush = true;
            continue;
        }

        if (uiState == UI_SPEAKING) setUi(UI_IDLE);
        updateUiTimeouts();

        if (!ensureUdp())
        {
            listeningForWake = false;
            needFlush = true;
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }

        // Gatilho manual por botão
        bool manual = false;
        if (buttonDown())
        {
            vTaskDelay(pdMS_TO_TICKS(30));
            manual = buttonDown();
        }

        // ---------------- CONVERSA CONTÍNUA ----------------
        if (conversationActive && !manual)
        {
            if (awaitingReply)
            {
                // Esperando a resposta: não captura nem envia áudio (poupa WiFi e evita falso wake)
                listeningForWake = false;
                needFlush = true;

                if (replyDropped)                         // servidor descartou (ruído / STT vazio)
                {
                    replyDropped  = false;
                    awaitingReply = false;

                    if (++noiseDrops > MAX_NOISE_DROPS)
                    {
                        logMsg("Muitas falas descartadas (ruido?) -> encerrando conversa.");
                        endConversation(true);
                    }
                    else
                    {
                        logMsg("Fala descartada (%u/%u) -> escutando de novo.",
                               (unsigned)noiseDrops, (unsigned)MAX_NOISE_DROPS);
                        followupPending = true;
                        followupAtMs    = millis() + 200;
                    }
                }
                else if ((int32_t)(millis() - replyDeadlineMs) > 0)
                {
                    logMsg("Sem resposta do servidor -> encerrando conversa.");
                    endConversation(true);
                }

                vTaskDelay(pdMS_TO_TICKS(20));
                continue;
            }

            if (followupPending)
            {
                listeningForWake = false;
                needFlush = true;

                if ((int32_t)(millis() - followupAtMs) < 0)
                {
                    vTaskDelay(pdMS_TO_TICKS(20));
                    continue;
                }

                followupPending = false;
                handleConversation(false, true);
                needFlush = true;
                continue;
            }

            conversationActive = false;      // estado inconsistente: volta ao modo wake word
        }

        if (needFlush)
        {
            resetFilters();
            flushMic();
            needFlush = false;
        }

        listeningForWake = true;

        if (wakeRequested || manual)
        {
            handleConversation(manual, false);
            if (manual) { while (buttonDown()) vTaskDelay(pdMS_TO_TICKS(10)); }
            needFlush = true;
            continue;
        }

        if (!readFrame())
        {
            vTaskDelay(1);
            continue;
        }

        processAudioBuffer(micSamples, FRAME_SAMPLES, NS_IN_WAKE_MODE);

        if (sendFrameUdp(0))
        {
            udpFailures = 0;
        }
        else if (++udpFailures >= MAX_UDP_FAILURES)
        {
            logMsg("Muitas falhas UDP; recriando socket.");
            udpFailures = 0;
            udpReady = false;
            vTaskDelay(pdMS_TO_TICKS(100));
        }
    }
}

// SETUP / LOOP
void setup()
{
    Serial.begin(921600);
    delay(1000);

    // Inicializa o display
    SPI.begin(TFT_SCLK, -1, TFT_MOSI, TFT_CS);

    tft.init(WIDTH, HEIGHT);
    tft.setSPISpeed(TFT_SPI_HZ);
    tft.setRotation(0);
    tft.invertDisplay(false);
    tft.fillScreen(ST77XX_BLACK);

    Serial.println("[DISPLAY] ST7789 inicializado");

    BaseType_t displayResult = xTaskCreatePinnedToCore(
        displayTask, "DisplayTask", 5120, nullptr, 1, nullptr, 1);

    if (displayResult != pdPASS) {
        Serial.println("[DISPLAY] Erro ao criar tarefa");
    }
    Serial.println();
    Serial.println("==========================================");
    Serial.println("        JOI VOICE ASSISTANT");
    Serial.println("==========================================");

    pinMode(BUTTON_PIN, INPUT_PULLUP);
    if (STATUS_LED_PIN >= 0) pinMode(STATUS_LED_PIN, OUTPUT);

    serialMutex = xSemaphoreCreateMutex();
    if (!serialMutex) fatal("ERRO: Serial Mutex.");

    if (!serverIp.fromString(SERVER_IP)) fatal("ERRO: SERVER_IP invalido.");

    // ---- I2S -----------------------------------------------
    setupI2S(I2S_MIC_PORT,     &i2sMicConfig,     &i2sMicPins,     "INMP441");
    setupI2S(I2S_SPEAKER_PORT, &i2sSpeakerConfig, &i2sSpeakerPins, "MAX98357A");
    initDsp();
    resetFilters();

    // ---- Buffer do TTS -------------------------------------
    size_t sz = TTS_STREAM_BYTES;
    while (sz >= 8192 && (ttsStream = xStreamBufferCreate(sz, 1)) == nullptr) sz /= 2;
    if (!ttsStream) fatal("ERRO: sem memoria para o buffer de TTS.");

    Serial.printf("TTS buffer: %u KB | pre-buffer: %u KB | heap livre: %u KB\n",
                  (unsigned)(sz / 1024), (unsigned)(PREBUFFER_BYTES / 1024),
                  (unsigned)(ESP.getFreeHeap() / 1024));

    // ---- Tasks ---------------------------------------------
    if (xTaskCreatePinnedToCore(audioTask, "AudioTask", 5120, NULL, 3, NULL, 1) != pdPASS)
        fatal("ERRO criando AudioTask.");

    if (xTaskCreatePinnedToCore(captureTask, "CaptureTask", 6144, NULL, 2, NULL, 1) != pdPASS)
        fatal("ERRO criando CaptureTask.");

    if (xTaskCreatePinnedToCore(mqttTask, "MQTTTask", 8192, NULL, 2, NULL, 0) != pdPASS)
        fatal("ERRO criando MQTTTask.");

    Serial.println("Core 0 -> MQTTTask (+ WiFi + OTA)");
    Serial.println("Core 1 -> AudioTask + CaptureTask + DisplayTask");
    Serial.println("Diga a wake word (ou aperte o botao GPIO 32) e fale apos o bip.");
    Serial.println("Depois da 1a vez, a conversa continua sozinha ate voce ficar em silencio.");
    Serial.println("JOI pronta.");
    Serial.println("==========================================");
}

void loop()
{
    vTaskDelete(NULL);
}