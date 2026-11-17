
import json
import paho.mqtt.client as mqtt

client = mqtt.Client(
    callback_api_version=mqtt.CallbackAPIVersion.VERSION2,
    client_id="neva-test-publisher"
)

client.connect("127.0.0.1", 1883, 60)

payload = {
    "commandId": "test-001",
    "action": "OPEN_APPLICATION",
    "application": "vscode"
}

message = json.dumps(payload)

result = client.publish(
    "joi/1/desktop/command",
    message,
    qos=1
)

result.wait_for_publish()

print("Comando enviado:")
print(message)

client.disconnect()
