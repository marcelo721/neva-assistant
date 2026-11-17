
import logging
import webbrowser
from urllib.parse import urlparse


logger = logging.getLogger(__name__)


class BrowserController:

    def open_website(self, address: str) -> dict:

        if not address or not isinstance(address, str):
            return {
                "success": False,
                "message": "Endereço do site não informado."
            }

        address = address.strip()

        # Adiciona HTTPS quando o usuário informa somente o domínio.
        if "://" not in address:
            address = f"https://{address}"

        try:
            parsed = urlparse(address)

            # Permite somente HTTP e HTTPS.
            if parsed.scheme.lower() not in ("http", "https"):
                return {
                    "success": False,
                    "message": "Protocolo não permitido."
                }

            if not parsed.hostname or " " in address:
                return {
                    "success": False,
                    "message": "Endereço inválido."
                }

            # Abre uma nova aba no navegador padrão do Windows.
            opened = webbrowser.open(
                address,
                new=2,
                autoraise=True
            )

            if not opened:
                return {
                    "success": False,
                    "message": "Não foi possível abrir o navegador."
                }

            logger.info("Site aberto: %s", address)

            return {
                "success": True,
                "message": "Site aberto no navegador.",
                "url": address
            }

        except Exception as error:
            logger.exception("Erro ao abrir site")

            return {
                "success": False,
                "message": f"Erro ao abrir site: {error}"
            }
