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

/*
 * FLUXO (o STT roda no servidor Python)
 *   1) Em espera: o mic transmite áudio por UDP (flags=0) -> servidor procura a wake word.
 *   2) Servidor detecta -> MQTT joi/1/wake/detected -> ESP32 toca BIP "pode falar".
 *   3) Após o bip, o ESP32 transmite a fala por UDP (flags=UTTERANCE).
 *   4) O servidor detecta o fim da fala, avisa por MQTT (joi/1/listen/end) e o ESP32
 *      toca o bip de "recebi" (ou o de erro). O servidor faz STT e fala com o backend.
 *   5) A resposta TTS chega por MQTT e toca no alto-falante (mic pausado, sem eco).
 *   Botão (GPIO 32): gatilho manual, equivale à wake word.
 *
 * ÁUDIO: DC-block + passa-alta + AGC (ganho automático). Sem noise gate: o áudio vai
 * contínuo, o que é melhor para o openWakeWord e para o Whisper. O fim de fala é
 * decidido no servidor.
 *
 * Pacote UDP: [seq uint32 BE][flags uint8][320 amostras PCM16 = 640 bytes]
 * Pacote só com o cabeçalho (5 bytes) = controle (flags=MANUAL: botão pressionado).
 *
 * ESTADO NA TELA/LED: ocioso (só animação) | ouvindo | processando | falando | erro.
 * OTA: ArduinoOTA (host "neva-joi"). Requer partição com 2 slots de app (ver OTA_*).
 *
 * OTIMIZAÇÕES DE LATÊNCIA (esta versão):
 *   - pré-buffer do TTS menor (4 KB ~ 125 ms)
 *   - TCP_NODELAY no MQTT
 *   - bips mais curtos e aquecimento do mic de 40 ms
 *   - bip "recebi" sem esperar o DMA esvaziar
 *   - buffer MQTT de 4 KB (menos pacotes por segundo de TTS)
 */

constexpr int      SAMPLE_RATE  = 16000;

// Frame de áudio (20 ms)
constexpr size_t   FRAME_SAMPLES = 320;
constexpr size_t   FRAME_BYTES   = FRAME_SAMPLES * sizeof(int16_t);

constexpr uint32_t MIC_WARMUP_SAMPLES = SAMPLE_RATE / 25;          // 40 ms (descartados e usados p/ aquecer filtros)

// Segurança: se o servidor nunca avisar o fim da escuta, o ESP32 desiste sozinho.
constexpr uint32_t UTTERANCE_MAX_MS = 30000;

// AGC (ganho automático do microfone)
constexpr float AGC_TARGET_RMS  = 3000.0f;   // nível alvo (RMS) do áudio enviado
constexpr float AGC_MIN_GAIN    = 2.0f;
constexpr float AGC_MAX_GAIN    = 30.0f;
constexpr float AGC_INIT_GAIN   = 10.0f;
constexpr float AGC_MIN_SIGNAL  = 100.0f;    // RMS (antes do ganho) abaixo disso = silêncio/ruído: não mexe no ganho
constexpr float AGC_ATTACK      = 0.30f;     // reduz o ganho rápido quando está alto
constexpr float AGC_RELEASE     = 0.02f;     // sobe o ganho devagar (~1 s)
constexpr float AGC_IDLE_DRIFT  = 0.005f;    // em silêncio o ganho volta devagar ao inicial
constexpr float LIMITER_LEVEL   = 30000.0f;

// Bips
constexpr float    BEEP_AMPLITUDE = 9000.0f;         // 0..32767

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
constexpr float TTS_PLAYBACK_GAIN = 1.5f;

// BOTÃO (GPIO 32 -> botão -> GND, pull-up interno)
constexpr int BUTTON_PIN = 32;

// LED de status (opcional): coloque o GPIO do LED aqui; -1 = desativado
constexpr int STATUS_LED_PIN = -1;

// SERVIDOR PYTHON (UDP)
const char*        SERVER_IP          = "10.0.0.102";
constexpr uint16_t SERVER_UDP_PORT    = 7000;
constexpr uint16_t LOCAL_UDP_PORT     = 7001;
constexpr size_t   UDP_HEADER_BYTES   = 5;
constexpr size_t   UDP_PACKET_BYTES   = UDP_HEADER_BYTES + FRAME_BYTES;
constexpr uint8_t  MAX_UDP_FAILURES   = 5;

constexpr uint8_t  FLAG_UTTERANCE = 0x01;
constexpr uint8_t  FLAG_MANUAL    = 0x02;

// REDE
const char* WIFI_SSID     = "CYBER INFO_PASTORA";
const char* WIFI_PASSWORD = "12345678";

const char* MQTT_SERVER = "10.0.0.102";
const int   MQTT_PORT   = 1883;

const char* TOPIC_START      = "joi/1/audio/tts/start";
const char* TOPIC_DATA       = "joi/1/audio/tts/data";
const char* TOPIC_END        = "joi/1/audio/tts/end";
const char* TOPIC_WAKE       = "joi/1/wake/detected";
const char* TOPIC_LISTEN_END = "joi/1/listen/end";    // payload: ok | no_speech | timeout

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
constexpr size_t   PREBUFFER_BYTES    = 4 * 1024;    // ~125 ms (antes 10 KB ~320 ms). Se picotar, suba p/ 6 KB
constexpr uint32_t TTS_TIMEOUT_MS     = 8000;
constexpr uint32_t SEND_TIMEOUT_MS    = 3000;
constexpr uint32_t SPEAKER_STUCK_MS   = 20000;

// DMA do alto-falante: 6 x 256 = 96 ms (antes 8 x 512 = 256 ms). Menor = bip mais rápido
// e menos atraso ao parar. Se o TTS começar a picotar, volte para 8 x 512.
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

enum : uint8_t { LISTEN_NONE = 0, LISTEN_OK = 1, LISTEN_FAIL = 2 };
volatile uint8_t  listenEnd        = LISTEN_NONE;   // resultado enviado pelo servidor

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
constexpr uint32_t FPS = 10;
constexpr uint32_t DISPLAY_FRAME_MS = 1000 / FPS;

Adafruit_ST7789 tft(TFT_CS, TFT_DC, TFT_RST);

constexpr size_t TOTAL_FRAMES = 10;

const uint16_t* frames[TOTAL_FRAMES] = {
    frame_001, frame_003, frame_004, frame_006,
    frame_008, frame_010, frame_012, frame_014, frame_016, frame_018
};

void showFrame(const uint16_t* frame)
{
    tft.startWrite();
    tft.setAddrWindow(0, 0, WIDTH, HEIGHT);
    tft.writePixels((uint16_t*)frame, (uint32_t)WIDTH * HEIGHT);
    tft.endWrite();
}

// Faixa de status na parte de baixo (só fora do estado ocioso, para não tapar a animação)
static void drawStatusOverlay(uint8_t state)
{
    uint16_t    color = ST77XX_WHITE;
    const char* label = "";

    switch (state)
    {
    case UI_LISTENING:  color = ST77XX_GREEN;   label = "Ouvindo";      break;
    case UI_PROCESSING: color = ST77XX_YELLOW;  label = "Processando";  break;
    case UI_SPEAKING:   color = ST77XX_MAGENTA; label = "Falando";      break;
    case UI_ERROR:      color = ST77XX_RED;     label = "Nao entendi";  break;
    default: return;
    }

    const bool blinkOn = ((millis() / 400) % 2) == 0;
    const int  y = HEIGHT - 36;

    tft.fillRect(0, y, WIDTH, 36, ST77XX_BLACK);
    tft.fillCircle(22, y + 18, 9, (state == UI_PROCESSING && !blinkOn) ? ST77XX_BLACK : color);
    tft.setTextSize(2);
    tft.setTextColor(color, ST77XX_BLACK);
    tft.setCursor(42, y + 11);
    tft.print(label);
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
    size_t i = 0;
    TickType_t lastWakeTime = xTaskGetTickCount();

    for (;;)
    {
        if (otaInProgress)
        {
            drawOtaScreen(otaPercent);
            vTaskDelay(pdMS_TO_TICKS(100));
            lastWakeTime = xTaskGetTickCount();
            continue;
        }
        otaDrawnPercent = -1;

        showFrame(frames[i]);
        i = (i + 1) % TOTAL_FRAMES;

        drawStatusOverlay(uiState);
        updateStatusLed();

        vTaskDelayUntil(&lastWakeTime, pdMS_TO_TICKS(DISPLAY_FRAME_MS));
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

// PROCESSAMENTO DO MICROFONE: DC-block + passa-alta (~100 Hz) + AGC + limiter
constexpr float DC_R      = 0.995f;
constexpr float HP_ALPHA  = 0.962f;

static float dc_x1 = 0, dc_y1 = 0;
static float hp_x1 = 0, hp_y1 = 0;
static float agcGain = AGC_INIT_GAIN;       // mantido entre gravações (não reinicia)

static int16_t micSamples[FRAME_SAMPLES];
static float   filtered[FRAME_SAMPLES];

static inline float removeDC(float x)
{
    float y = x - dc_x1 + DC_R * dc_y1;
    dc_x1 = x;
    dc_y1 = y;
    return y;
}

static inline float highPass(float x)
{
    float y = HP_ALPHA * (hp_y1 + x - hp_x1);
    hp_x1 = x;
    hp_y1 = y;
    return y;
}

// Zera só os filtros. O ganho do AGC é mantido de propósito.
void resetFilters()
{
    dc_x1 = dc_y1 = hp_x1 = hp_y1 = 0.0f;
}

void processAudioBuffer(int16_t* buf, size_t n)
{
    if (n == 0) return;
    if (n > FRAME_SAMPLES) n = FRAME_SAMPLES;

    // 1) filtros + energia
    float sumSq = 0.0f;
    for (size_t i = 0; i < n; i++)
    {
        float x = highPass(removeDC((float)buf[i]));
        filtered[i] = x;
        sumSq += x * x;
    }
    const float rms = sqrtf(sumSq / (float)n);

    // 2) AGC: só reage a sinal real (>= AGC_MIN_SIGNAL); em ruído/silêncio o ganho fica parado
    float newGain;
    if (rms >= AGC_MIN_SIGNAL)
    {
        const float desired = std::min(AGC_MAX_GAIN, std::max(AGC_MIN_GAIN, AGC_TARGET_RMS / rms));
        const float k = (desired < agcGain) ? AGC_ATTACK : AGC_RELEASE;
        newGain = agcGain + (desired - agcGain) * k;
    }
    else
    {
        newGain = agcGain + (AGC_INIT_GAIN - agcGain) * AGC_IDLE_DRIFT;
    }

    // 3) aplica com rampa dentro do frame (sem "degraus") + limiter
    for (size_t i = 0; i < n; i++)
    {
        const float g = agcGain + (newGain - agcGain) * ((float)(i + 1) / (float)n);
        float v = filtered[i] * g;
        if (v >  LIMITER_LEVEL) v =  LIMITER_LEVEL;
        if (v < -LIMITER_LEVEL) v = -LIMITER_LEVEL;
        buf[i] = (int16_t)v;
    }

    agcGain = newGain;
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

// BIPS (tocados direto no I2S do alto-falante; só quando speakerBusy == false)
enum BeepType { BEEP_LISTEN, BEEP_DONE, BEEP_ERROR };

static void playTone(float freq, uint32_t ms)
{
    static int16_t buf[256];

    const uint32_t total = (uint32_t)SAMPLE_RATE * ms / 1000;
    const uint32_t fade  = (uint32_t)SAMPLE_RATE * 5 / 1000;   // 5 ms de rampa (sem estalo)
    const float    step  = 2.0f * (float)M_PI * freq / (float)SAMPLE_RATE;

    float phase = 0.0f;
    uint32_t done = 0;

    while (done < total)
    {
        const size_t n = std::min<uint32_t>(256, total - done);

        for (size_t i = 0; i < n; i++)
        {
            const uint32_t idx = done + (uint32_t)i;
            float env = 1.0f;
            if (idx < fade)               env = (float)idx / (float)fade;
            else if (total - idx < fade)  env = (float)(total - idx) / (float)fade;

            buf[i] = (int16_t)(sinf(phase) * BEEP_AMPLITUDE * env);
            phase += step;
            if (phase > 2.0f * (float)M_PI) phase -= 2.0f * (float)M_PI;
        }

        const uint8_t* p = (const uint8_t*)buf;
        size_t remaining = n * sizeof(int16_t);
        while (remaining > 0)
        {
            size_t written = 0;
            if (i2s_write(I2S_SPEAKER_PORT, p, remaining, &written, pdMS_TO_TICKS(500)) != ESP_OK
                || written == 0) return;
            p += written;
            remaining -= written;
        }
        done += (uint32_t)n;
    }
}

static void playBeep(BeepType type)
{
    switch (type)
    {
    case BEEP_LISTEN:                       // sobe: "pode falar" (120 ms no total)
        playTone(988.0f, 50);
        playTone(1319.0f, 70);
        break;
    case BEEP_DONE:                         // "entendi, processando" (60 ms)
        playTone(1319.0f, 60);
        break;
    case BEEP_ERROR:                        // grave: nada captado / falha
        playTone(330.0f, 250);
        break;
    }

    // Só o bip de "pode falar" precisa esperar o DMA esvaziar (o mic começa a captar logo
    // em seguida e não pode ouvir o bip). Nos demais não há pressa: segue direto.
    if (type == BEEP_LISTEN)
        vTaskDelay(pdMS_TO_TICKS(DMA_DRAIN_MS));
}

// AUDIO TASK (core 1, prioridade 3) — reprodução do TTS
enum AudioState { ST_IDLE, ST_BUFFERING, ST_PLAYING };

static void drainStream()
{
    static uint8_t trash[PLAY_CHUNK_BYTES];
    while (xStreamBufferReceive(ttsStream, trash, sizeof(trash), 0) > 0) {}
}

static void applyPlaybackGain(uint8_t* data, size_t bytes)
{
    const size_t samples = bytes / sizeof(int16_t);

    for (size_t i = 0; i < samples; i++)
    {
        int16_t sample;
        memcpy(&sample, data + i * sizeof(int16_t), sizeof(sample));

        float amplified = sample * TTS_PLAYBACK_GAIN;
        if (amplified >  32767.0f) amplified =  32767.0f;
        if (amplified < -32768.0f) amplified = -32768.0f;

        sample = (int16_t)amplified;
        memcpy(data + i * sizeof(int16_t), &sample, sizeof(sample));
    }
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

            if (usable > 0) applyPlaybackGain(chunk, usable);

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
        // Só aceita se o mic está em modo espera (ignora durante escuta/TTS)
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
        const bool ok = (length == 2 && memcmp(payload, "ok", 2) == 0);
        listenEnd = ok ? LISTEN_OK : LISTEN_FAIL;
        logMsg("MQTT LISTEN END (%s)", ok ? "ok" : "falha");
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
            & mqttClient.subscribe(TOPIC_LISTEN_END);

    logMsg("MQTT conectado, subscribe=%s", ok ? "OK" : "ERRO");
    return true;
}

void mqttTask(void* parameter)
{
    setupWiFi();
    setupOTA();

    mqttClient.setServer(MQTT_SERVER, MQTT_PORT);
    mqttClient.setBufferSize(4096);
    mqttClient.setKeepAlive(30);
    mqttClient.setSocketTimeout(5);
    mqttClient.setCallback(mqttCallback);

    uint32_t lastWifiRetry = 0;
    uint32_t lastMqttTry   = 0;

    for (;;)
    {
        if (WiFi.status() != WL_CONNECTED)
        {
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

// Pacote só com cabeçalho: avisa o servidor que o botão foi pressionado.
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

// Sequência após a wake word (ou botão): bip -> transmite a fala -> bip de resultado.
static void handleConversation(bool manual)
{
    listeningForWake = false;
    wakeRequested    = false;

    if (speakerBusy) return;

    listenEnd = LISTEN_NONE;
    setUi(UI_LISTENING);

    if (manual)
    {
        sendControlPacket(FLAG_MANUAL);
        vTaskDelay(pdMS_TO_TICKS(10));
        sendControlPacket(FLAG_MANUAL);      // repete: UDP pode perder
    }

    logMsg("Ativada! Bip e escuta.");
    playBeep(BEEP_LISTEN);                   // "pode falar"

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

        processAudioBuffer(micSamples, FRAME_SAMPLES);

        if (sendFrameUdp(FLAG_UTTERANCE)) failures = 0;
        else if (++failures >= 50)
        {
            logMsg("Falha UDP durante a fala; abortando.");
            result = LISTEN_FAIL;
            break;
        }
    }

    if (speakerBusy) return;                 // TTS começou; não mexe no alto-falante

    if (result == LISTEN_OK)
    {
        setUi(UI_PROCESSING, UI_PROCESSING_MAX_MS);
        playBeep(BEEP_DONE);
    }
    else
    {
        setUi(UI_ERROR, UI_ERROR_MS);
        playBeep(BEEP_ERROR);
    }
}

void captureTask(void* parameter)
{
    logMsg("[CAPTURE] Pronta. Aguardando wake word (ou botao).");

    bool needFlush = true;

    for (;;)
    {
        // Atualização OTA em andamento: não mexe em mic/rede
        if (otaInProgress)
        {
            listeningForWake = false;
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

        if (needFlush)
        {
            resetFilters();
            flushMic();
            needFlush = false;
        }

        listeningForWake = true;

        // Gatilho manual por botão
        bool manual = false;
        if (buttonDown())
        {
            vTaskDelay(pdMS_TO_TICKS(30));
            manual = buttonDown();
        }

        if (wakeRequested || manual)
        {
            handleConversation(manual);
            if (manual) { while (buttonDown()) vTaskDelay(pdMS_TO_TICKS(10)); }
            needFlush = true;
            continue;
        }

        if (!readFrame())
        {
            vTaskDelay(1);
            continue;
        }

        processAudioBuffer(micSamples, FRAME_SAMPLES);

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
        displayTask, "DisplayTask", 4096, nullptr, 1, nullptr, 1);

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
    Serial.println("JOI pronta.");
    Serial.println("==========================================");
}

void loop()
{
    vTaskDelete(NULL);
}