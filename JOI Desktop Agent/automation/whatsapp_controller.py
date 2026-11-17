import json
import os
import time
import tkinter
import unicodedata
from pathlib import Path
from urllib.parse import quote

from pywinauto import Desktop
from pywinauto.keyboard import send_keys

# contacts.json (opcional), na mesma pasta deste arquivo:
# {"nane": "5588999999999"}   -> DDI + DDD + número, só dígitos
CONTACTS_FILE = Path(__file__).with_name("contacts.json")


class WhatsAppController:

    SEARCH_FIELD_ID = "_r_e_"

    def __init__(self):
        self.desktop = Desktop(backend="uia")
        self.window = None
        self.contacts = self._load_contacts()

    # ------------------------------------------------------------------
    # Utilidades
    # ------------------------------------------------------------------
    @staticmethod
    def normalize(text):
        text = unicodedata.normalize("NFKD", text)
        text = "".join(c for c in text if not unicodedata.combining(c))
        return " ".join(text.casefold().split())

    def _load_contacts(self):
        try:
            data = json.loads(CONTACTS_FILE.read_text(encoding="utf-8"))
            return {self.normalize(k): "".join(ch for ch in str(v) if ch.isdigit())
                    for k, v in data.items()}
        except Exception:
            return {}

    @staticmethod
    def _set_clipboard(text):
        root = tkinter.Tk()
        root.withdraw()
        root.clipboard_clear()
        root.clipboard_append(text)
        root.update()
        root.destroy()

    def _paste(self, text):
        self._set_clipboard(text)
        time.sleep(0.15)
        send_keys("^v")
        time.sleep(0.3)

    def connect(self, timeout=15):
        deadline = time.time() + timeout
        best, best_area = None, 0
        while time.time() < deadline and best is None:
            for w in self.desktop.windows(title_re=".*WhatsApp.*"):
                try:
                    rect = w.rectangle()
                    area = rect.width() * rect.height()
                    if area > best_area:
                        best, best_area = w, area
                except Exception:
                    continue
            if best is None:
                time.sleep(1)
        if best is None:
            return False
        try:
            self.window = self.desktop.window(handle=best.handle)
            if self.window.get_show_state() == 2:
                self.window.restore()
            self.window.set_focus()
            time.sleep(0.5)
            return True
        except Exception as error:
            print(f"Erro ao conectar ao WhatsApp: {error}", flush=True)
            return False

    # ------------------------------------------------------------------
    # Localizar campos (UIA)
    # ------------------------------------------------------------------
    def _find_search_field(self):
        edits = self.window.descendants(control_type="Edit")
        for field in edits:
            rect = field.rectangle()
            if (field.is_visible() and field.is_enabled()
                    and field.automation_id() == self.SEARCH_FIELD_ID
                    and rect.top < 200 and rect.left < 500):
                return field
        for field in edits:
            rect = field.rectangle()
            if (field.is_visible() and field.is_enabled()
                    and rect.top < 200 and rect.left < 500):
                return field
        return None

    def _find_message_box(self):
        win_rect = self.window.rectangle()
        middle = (win_rect.top + win_rect.bottom) // 2
        best = None
        for field in self.window.descendants(control_type="Edit"):
            rect = field.rectangle()
            if (field.is_visible() and field.is_enabled()
                    and rect.top > middle and rect.left > 400):
                if best is None or rect.top > best.rectangle().top:
                    best = field
        return best

    def _wait_message_box(self, timeout=8):
        deadline = time.time() + timeout
        while time.time() < deadline:
            box = self._find_message_box()
            if box is not None:
                return box
            time.sleep(0.5)
        return None

    @staticmethod
    def _box_text(box):
        try:
            return (box.get_value() or "").strip()
        except Exception:
            try:
                return (box.window_text() or "").strip()
            except Exception:
                return None

    # ------------------------------------------------------------------
    # Abrir conversa por nome
    # ------------------------------------------------------------------
    def open_contact(self, contact_name):
        if not self.connect():
            return {"success": False,
                    "message": "Não foi possível conectar ao WhatsApp."}
        try:
            search = self._find_search_field()
            if search is None:
                return {"success": False,
                        "message": "Campo de pesquisa não encontrado."}

            search.click_input()
            time.sleep(0.3)
            send_keys("^a{BACKSPACE}")
            self._paste(contact_name)
            time.sleep(2)
            send_keys("{DOWN}")
            time.sleep(0.3)
            send_keys("{ENTER}")
            time.sleep(1.5)

            if self._wait_message_box() is None:
                return {"success": False,
                        "message": "A conversa não abriu (caixa de mensagem "
                                   "não encontrada). Contato existe?"}
            return {"success": True, "message": "Conversa aberta.",
                    "contact": contact_name}
        except Exception as error:
            return {"success": False,
                    "message": f"Erro ao abrir conversa: {error}"}

    # ------------------------------------------------------------------
    # Enviar mensagem
    # ------------------------------------------------------------------
    def _message_visible(self, message):
        """True se o texto aparece na área da conversa (fora da caixa)."""
        snippet = self.normalize(message)[:20]
        for c in self.window.descendants():
            try:
                if c.element_info.control_type == "Edit":
                    continue
                if c.rectangle().left < 400:
                    continue
                if snippet and snippet in self.normalize(c.window_text()):
                    return True
            except Exception:
                continue
        return False

    def _click_send_button(self):
        for b in self.window.descendants(control_type="Button"):
            try:
                if (b.is_visible()
                        and self.normalize(b.window_text()) in ("enviar", "send")):
                    b.click_input()
                    return True
            except Exception:
                continue
        return False

    def _type_and_send(self, box, message):
        box.click_input()
        time.sleep(0.4)
        self._paste(message)
        time.sleep(0.5)

        in_box = self._box_text(box)
        print(f"[debug] texto na caixa após colar: {in_box!r}", flush=True)

        send_keys("{ENTER}")
        time.sleep(1.5)

        remaining = self._box_text(box)
        if remaining and message.strip()[:20] in remaining:
            # Enter não enviou: tenta o botão de enviar
            if not self._click_send_button():
                return {"success": False,
                        "message": "O texto ficou na caixa e o botão Enviar "
                                   "não foi encontrado."}
            time.sleep(1.5)

        if self._message_visible(message):
            return {"success": True, "message": "Mensagem enviada.",
                    "text": message}

        return {"success": False,
                "message": "Não consegui confirmar o envio: a mensagem não "
                           "aparece na conversa."}

    def send_message(self, contact_name, message):
        try:
            phone = self.contacts.get(self.normalize(contact_name))

            if phone:
                os.startfile(f"whatsapp://send?phone={phone}&text={quote(message)}")
                time.sleep(3)
                if not self.connect():
                    return {"success": False,
                            "message": "Não foi possível conectar ao WhatsApp."}
                box = self._wait_message_box()
                if box is None:
                    return {"success": False,
                            "message": "Caixa de mensagem não encontrada."}
                box.click_input()
                time.sleep(0.5)
                send_keys("{ENTER}")  # texto já veio preenchido pelo link
                time.sleep(1)
                remaining = self._box_text(box)
                if remaining and message.strip()[:20] in remaining:
                    return {"success": False,
                            "message": "O texto ficou na caixa, não foi enviado."}
                return {"success": True, "message": "Mensagem enviada.",
                        "contact": contact_name, "text": message}

            opened = self.open_contact(contact_name)
            if not opened["success"]:
                return opened

            box = self._wait_message_box()
            result = self._type_and_send(box, message)
            result["contact"] = contact_name
            return result

        except Exception as error:
            return {"success": False,
                    "message": f"Erro ao enviar mensagem: {error}"}

    # ------------------------------------------------------------------
    # Diagnóstico
    # ------------------------------------------------------------------
    def dump_controls(self):
        """Lista os controles visíveis; útil para ver como o WhatsApp
        expõe a interface na sua versão."""
        if not self.connect():
            print("Sem conexão.")
            return
        for c in self.window.descendants():
            try:
                if not c.is_visible():
                    continue
                r = c.rectangle()
                print(f"{c.element_info.control_type:12} "
                      f"id={c.automation_id()!r:14} "
                      f"({r.left},{r.top},{r.right},{r.bottom}) "
                      f"{c.window_text()[:50]!r}")
            except Exception:
                continue