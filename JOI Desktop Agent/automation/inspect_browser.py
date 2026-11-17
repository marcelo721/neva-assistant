
import time

from automation.browser_controller import BrowserController


def main():

    print("===== JOI BROWSER TEST =====")


    browser = BrowserController()

    # Site que será aberto.
    url = "https://www.youtube.com"

    print(f"\nAbrindo site: {url}")

    result = browser.open_website(url)

    print("\n===== RESULTADO =====")
    print(result)

    if result["success"]:
        print("\n[SUCESSO] Site aberto no navegador.")

        time.sleep(2)

        print("[OK] Teste finalizado.")

    else:
        print("\n[FALHA] Não foi possível abrir o site.")


if __name__ == "__main__":
    main()
