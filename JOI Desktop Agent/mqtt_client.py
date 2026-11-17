
import json
import logging

import paho.mqtt.client as mqtt

from app_controller import AppController
from automation.browser_controller import BrowserController

from config import (
    MQTT_BROKER,
    MQTT_PORT,
    MQTT_USERNAME,
    MQTT_PASSWORD,
    MQTT_COMMAND_TOPIC,
    MQTT_RESULT_TOPIC,
    MQTT_CLIENT_ID
)


logger = logging.getLogger(__name__)


class NevaMQTTClient:

    def __init__(self):

        # Controlador de aplicativos Windows.
        self.app_controller = AppController()

        # Controlador de navegador.
        self.browser_controller = BrowserController()

        # Cliente MQTT Paho 2.x.
        self.client = mqtt.Client(
            callback_api_version=mqtt.CallbackAPIVersion.VERSION2,
            client_id=MQTT_CLIENT_ID,
            protocol=mqtt.MQTTv311
        )

        # Autenticação MQTT, caso configurada.
        if MQTT_USERNAME:
            self.client.username_pw_set(
                MQTT_USERNAME,
                MQTT_PASSWORD
            )

        # Callbacks.
        self.client.on_connect = self.on_connect
        self.client.on_message = self.on_message
        self.client.on_disconnect = self.on_disconnect

    # =====================================================
    # CONEXÃO MQTT
    # =====================================================

    def on_connect(
        self,
        client,
        userdata,
        flags,
        reason_code,
        properties
    ):

        if reason_code.is_failure:
            logger.error(
                "Falha na conexão MQTT: %s",
                reason_code
            )
            return

        logger.info("Conectado ao broker MQTT.")

        client.subscribe(
            MQTT_COMMAND_TOPIC,
            qos=1
        )

        logger.info(
            "Inscrito no tópico: %s",
            MQTT_COMMAND_TOPIC
        )

    def on_disconnect(
        self,
        client,
        userdata,
        disconnect_flags,
        reason_code,
        properties
    ):
        logger.warning(
            "Desconectado do broker MQTT: %s",
            reason_code
        )

    # =====================================================
    # PUBLICAÇÃO DE RESULTADOS
    # =====================================================

    def publish_result(self, result):

        try:
            payload = json.dumps(
                result,
                ensure_ascii=False
            )

            info = self.client.publish(
                MQTT_RESULT_TOPIC,
                payload,
                qos=1
            )

            if info.rc != mqtt.MQTT_ERR_SUCCESS:
                logger.error(
                    "Falha ao publicar resultado MQTT: %s",
                    info.rc
                )

            else:
                logger.info(
                    "Resultado publicado: %s",
                    payload
                )

        except Exception:
            logger.exception(
                "Erro ao publicar resultado MQTT."
            )

    # =====================================================
    # PROCESSAMENTO DE COMANDOS
    # =====================================================

    def on_message(self, client, userdata, message):

        try:
            payload = message.payload.decode("utf-8")

            logger.info(
                "Comando recebido: %s",
                payload
            )

            data = json.loads(payload)

            command_id = data.get("commandId")
            action = data.get("action", "").upper()
            application = data.get("application")
            result = None

            # ---------------------------------------------
            # ABRIR APLICATIVO
            # ---------------------------------------------

            if action == "OPEN_APPLICATION":

                if not application:
                    result = {
                        "success": False,
                        "message": "Aplicativo não informado."
                    }

                else:
                    result = self.app_controller.open_app(
                        application
                    )

            # ---------------------------------------------
            # FECHAR APLICATIVO
            # ---------------------------------------------

            elif action == "CLOSE_APPLICATION":

                if not application:
                    result = {
                        "success": False,
                        "message": "Aplicativo não informado."
                    }

                else:
                    result = self.app_controller.close_app(
                        application
                    )

            # ---------------------------------------------
            # ABRIR SITE NO NAVEGADOR
            # ---------------------------------------------

            elif action == "OPEN_URL":

                url = data.get("url")

                if not url:
                    result = {
                        "success": False,
                        "message": "URL não informada."
                    }

                else:
                    result = self.browser_controller.open_website(
                        url
                    )

            # ---------------------------------------------
            # AÇÃO DESCONHECIDA
            # ---------------------------------------------

            else:
                result = {
                    "success": False,
                    "message": f"Ação desconhecida: {action}"
                }

            # ---------------------------------------------
            # PUBLICAR RESPOSTA
            # ---------------------------------------------

            response = {
                "commandId": command_id,
                "action": action,
                **(result or {
                    "success": False,
                    "message": "Nenhum resultado retornado."
                })
            }

            if application:
                response["application"] = application

            self.publish_result(response)

        except json.JSONDecodeError:
            logger.exception("Payload JSON inválido.")

            self.publish_result({
                "success": False,
                "message": "Payload JSON inválido."
            })

        except Exception:
            logger.exception(
                "Erro ao processar comando MQTT."
            )

            self.publish_result({
                "success": False,
                "message": "Erro interno ao executar comando."
            })

    # =====================================================
    # INICIALIZAÇÃO
    # =====================================================

    def start(self):

        logger.info("Iniciando JOI Desktop Agent...")

        try:
            self.client.connect(
                MQTT_BROKER,
                MQTT_PORT,
                keepalive=60
            )

            logger.info(
                "Conectando ao broker %s:%s",
                MQTT_BROKER,
                MQTT_PORT
            )

            self.client.loop_forever()

        except KeyboardInterrupt:
            logger.info("Encerrando JOI Desktop Agent...")

        except Exception:
            logger.exception(
                "Erro ao iniciar conexão MQTT."
            )

        finally:
            self.client.disconnect()
