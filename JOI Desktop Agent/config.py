
MQTT_BROKER = "127.0.0.1"
MQTT_PORT = 1883

MQTT_USERNAME = None
MQTT_PASSWORD = None

DEVICE_ID = 1

MQTT_COMMAND_TOPIC = f"joi/{DEVICE_ID}/desktop/command"
MQTT_RESULT_TOPIC = f"joi/{DEVICE_ID}/desktop/result"

MQTT_CLIENT_ID = "neva-desktop-agent"


APP_ALIASES = {
    "whatsapp": ["whatsapp", "whats", "whats app"],
    "vscode": ["vscode", "vs code", "visual studio code"],
    "spotify": ["spotify"],
    "discord": ["discord"],
    "telegram": ["telegram"],
    "steam": ["steam"]
}


APP_PROCESSES = {
    "whatsapp": ["WhatsApp.exe"],
    "vscode": ["Code.exe"],
    "spotify": ["Spotify.exe"],
    "discord": ["Discord.exe"],
    "telegram": ["Telegram.exe"],
    "steam": ["steam.exe"]
}
