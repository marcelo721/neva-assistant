# JOI Wake Word — ESP32 Arduino + Python + MQTT

Projeto mínimo, separado do firmware principal, para transmitir áudio do INMP441 pela rede local e detectar uma palavra de ativação no computador.

## Arquitetura

`INMP441 -> ESP32 (Arduino) -> UDP/Wi-Fi -> Python/openWakeWord -> MQTT -> Spring Boot`

- ESP32: captura PCM mono a 16 kHz e envia pacotes UDP de 20 ms.
- Python: agrupa os pacotes em janelas de 80 ms e executa openWakeWord.
- MQTT: ao detectar, publica JSON em `joi/1/wake/detected`.

## Atenção sobre a palavra "Joi"

O pacote openWakeWord não fornece um modelo pronto que reconheça especificamente "Joi". O valor padrão `hey_jarvis` serve somente para validar o transporte de áudio e o pipeline de inferência. **Ele não detectará a palavra "Joi".**

Para reconhecimento real de "Joi", será necessário treinar/obter um modelo personalizado compatível com openWakeWord e salvá-lo como ONNX. Depois execute o servidor apontando para esse arquivo com `--model caminho/para/joi.onnx`.

Não basta renomear `hey_jarvis.onnx` para `joi.onnx`: isso não altera o que a rede aprendeu.

## 1. Configurar ESP32

Abra `esp32/src/main.cpp` e altere:

- `WIFI_SSID`
- `WIFI_PASSWORD`
- `SERVER_IP`: IPv4 do computador que executará Python
- `SERVER_UDP_PORT`: mantenha `7000`, igual ao servidor

O INMP441 está configurado assim:

| INMP441 | ESP32 |
|---|---:|
| SCK / BCLK | GPIO 27 |
| WS / LRCLK | GPIO 15 |
| SD / DOUT | GPIO 21 |
| L/R | GND (canal esquerdo) |
| GND | GND |
| VDD | 3V3 |

No PlatformIO, abra a pasta `esp32`, compile e grave:

```bash
pio run -t upload
pio device monitor
```

O projeto usa `framework = arduino` e a API I2S legada disponibilizada pelo Arduino-ESP32 2.x, via PlatformIO `espressif32@6.10.0`.

## 2. Preparar Python no Windows

Use Python 3.10 ou 3.11 em um ambiente virtual:

```powershell
cd python_server
py -3.11 -m venv .venv
.\.venv\Scripts\Activate.ps1
python -m pip install --upgrade pip
pip install -r requirements.txt
```

O computador e a ESP32 precisam estar na mesma rede. Libere a porta UDP 7000 no Firewall do Windows para redes privadas.

## 3. MQTT

É necessário ter um broker MQTT acessível. Se o broker estiver no mesmo computador:

```powershell
python server.py --mqtt-host 127.0.0.1
```

Se o broker estiver em outra máquina, informe o IP dela:

```powershell
python server.py --mqtt-host 192.168.1.50
```

O servidor UDP escuta em `0.0.0.0:7000`.

## 4. Testar o transporte antes do modelo JOI

Execute:

```powershell
python server.py --model hey_jarvis --threshold 0.55 --mqtt-host 127.0.0.1
```

Esse teste verifica se:
1. o Python recebe pacotes UDP da ESP32;
2. o áudio chega ao mecanismo openWakeWord;
3. o servidor consegue publicar um evento MQTT quando o modelo de teste é acionado.

Para ouvir/validar o microfone, fale próximo dele e observe os logs de confiança. O modelo `hey_jarvis` é apenas um teste do pipeline, não é o modelo final da JOI.

## 5. Usar o modelo personalizado JOI

Quando houver um modelo treinado/exportado em ONNX:

```powershell
python server.py --model .\models\joi.onnx --threshold 0.60 --mqtt-host 127.0.0.1
```

Ajuste o limiar com gravações reais. Um limiar baixo pode gerar falsos positivos; um limiar alto pode deixar de reconhecer a palavra.

## 6. Evento MQTT

Tópico padrão:

`joi/1/wake/detected`

Payload:

```json
{
  "event": "wake_detected",
  "deviceId": "joi-1",
  "wakeWord": "joi",
  "model": "nome_do_modelo",
  "score": 0.82,
  "timestamp": 1794080000000
}
```

O backend Spring Boot deve assinar esse tópico e iniciar o fluxo de atendimento. O servidor Python não chama diretamente a API de STT; ele apenas sinaliza a ativação.

## Observações técnicas

- UDP foi escolhido para reduzir latência e overhead. Pacotes perdidos não são retransmitidos.
- O cabeçalho de cada datagrama contém um contador de sequência de 32 bits em big-endian; o PCM é little-endian.
- O ESP32 envia 320 amostras por pacote (20 ms); Python agrega 4 pacotes para formar 1280 amostras (80 ms).
- O nível do INMP441 pode exigir ajuste do deslocamento `rawSamples[i] >> 14` em `main.cpp`.
- Esta versão é um protótipo de streaming contínuo. Ainda não implementa criptografia, autenticação UDP ou reconexão MQTT com política avançada.
