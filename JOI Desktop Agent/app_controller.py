
# app_controller.py

import json
import subprocess
import unicodedata
import ctypes
import psutil

from ctypes import wintypes

from config import APP_ALIASES, APP_PROCESSES


def normalize(value):
    value = unicodedata.normalize("NFKD", value.lower())
    return "".join(
        char for char in value
        if not unicodedata.combining(char)
    ).strip()


class AppController:
    

    def __init__(self):
        self.apps = self._load_installed_apps()

    def _load_installed_apps(self):

        script = (
            "Get-StartApps | "
            "Select-Object Name, AppID | "
            "ConvertTo-Json -Compress"
        )

        result = subprocess.run(
            [
                "powershell.exe",
                "-NoProfile",
                "-Command",
                script
            ],
            capture_output=True,
            text=True,
            timeout=15
        )

        if result.returncode != 0:
            raise RuntimeError(
                f"Erro ao consultar aplicativos: {result.stderr}"
            )

        if not result.stdout.strip():
            return []

        data = json.loads(result.stdout)

        if isinstance(data, dict):
            data = [data]

        return data

    def _resolve_app(self, requested_name):

        requested = normalize(requested_name)

        # Primeiro, identifica o alias autorizado.
        app_key = None

        for key, aliases in APP_ALIASES.items():

            normalized_aliases = [
                normalize(alias) for alias in aliases
            ]

            if requested == normalize(key):
                app_key = key
                break

            if requested in normalized_aliases:
                app_key = key
                break

        if app_key is None:
            return None, None

        # Localiza o aplicativo instalado.
        aliases = APP_ALIASES[app_key]

        for app in self.apps:

            installed_name = normalize(app["Name"])

            for alias in aliases:

                alias = normalize(alias)

                if (
                    installed_name == alias
                    or alias in installed_name
                ):
                    return app_key, app["AppID"]

        return app_key, None

    def open_app(self, requested_name):

        app_key, app_id = self._resolve_app(
            requested_name
        )

        if app_key is None:
            return {
                "success": False,
                "message": "Aplicativo não autorizado."
            }

        if app_id is None:
            return {
                "success": False,
                "message": "Aplicativo não encontrado no Windows."
            }

        try:

            subprocess.Popen([
                "explorer.exe",
                f"shell:AppsFolder\\{app_id}"
            ])

            return {
                "success": True,
                "application": app_key,
                "message": f"Abrindo {app_key}."
            }

        except Exception as error:

            return {
                "success": False,
                "message": str(error)
            }

    def close_app(self, requested_name):

        app_key, _ = self._resolve_app(
            requested_name
        )

        if app_key is None:
            return {
                "success": False,
                "message": "Aplicativo não autorizado."
            }

        process_names = APP_PROCESSES.get(
            app_key, []
        )

        target_pids = set()

        for process in psutil.process_iter(
            ["pid", "name"]
        ):

            try:
                name = process.info["name"]

                if name and name.lower() in [
                    p.lower() for p in process_names
                ]:
                    target_pids.add(process.info["pid"])

            except (
                psutil.NoSuchProcess,
                psutil.AccessDenied
            ):
                continue

        if not target_pids:
            return {
                "success": False,
                "message": "Aplicativo não está em execução."
            }

        user32 = ctypes.windll.user32

        WM_CLOSE = 0x0010
        sent = []

        @ctypes.WINFUNCTYPE(
            wintypes.BOOL,
            wintypes.HWND,
            wintypes.LPARAM
        )
        def enum_callback(hwnd, _):

            if not user32.IsWindowVisible(hwnd):
                return True

            pid = wintypes.DWORD()

            user32.GetWindowThreadProcessId(
                hwnd,
                ctypes.byref(pid)
            )

            if pid.value in target_pids:

                if user32.PostMessageW(
                    hwnd,
                    WM_CLOSE,
                    0,
                    0
                ):
                    sent.append(pid.value)

            return True

        user32.EnumWindows(enum_callback, 0)

        if not sent:
            return {
                "success": False,
                "message": "Nenhuma janela principal encontrada."
            }

        return {
            "success": True,
            "application": app_key,
            "message": f"Solicitado fechamento de {app_key}."
        }
