
# main.py

import logging

from mqtt_client import NevaMQTTClient


logging.basicConfig(
    level=logging.INFO,
    format=(
        "%(asctime)s | "
        "%(levelname)s | "
        "%(name)s | "
        "%(message)s"
    )
)


def main():

    print("""
    =====================================
             NEVA DESKTOP AGENT
    =====================================
    """)

    agent = NevaMQTTClient()
    agent.start()


if __name__ == "__main__":
    main()
