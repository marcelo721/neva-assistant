import time

from app_controller import AppController
from automation.whatsapp_controller import WhatsAppController

CONTATO = "bambi dos compuiter"   # nome do contato OU do grupo
MENSAGEM = "Oi! Mensagem enviada pela automação."


def main():
    app = AppController()

    result = app.open_app("whatsapp")
    print(result)

    if not result["success"]:
        return

    time.sleep(5)  # espera o WhatsApp carregar

    whatsapp = WhatsAppController()

    result = whatsapp.send_message(CONTATO, MENSAGEM)
    print(result)

    # Se houver mais de um resultado, a lista vem em result["results"]
    # e você pode ser mais específico no nome do contato/grupo.


if __name__ == "__main__":
    main()