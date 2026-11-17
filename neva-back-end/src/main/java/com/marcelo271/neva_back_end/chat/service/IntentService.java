
package com.marcelo271.neva_back_end.chat.service;

import com.marcelo271.neva_back_end.ai.Dto.GroqMessage;
import com.marcelo271.neva_back_end.ai.service.GroqService;
import com.marcelo271.neva_back_end.chat.enums.Intent;
import org.springframework.stereotype.Service;

import java.util.ArrayList;
import java.util.List;

@Service
public class IntentService {

    private final GroqService groqService;

    public IntentService(GroqService groqService) {
        this.groqService = groqService;
    }

    public Intent classify(String message) {

        List<GroqMessage> messages = new ArrayList<>();

        messages.add(new GroqMessage(
                "system",
                """
                Classifique a mensagem do usuário em apenas
                uma das categorias:

                CHAT:
                - Perguntas e conversas.
                - Pedidos de informação.
                - Assuntos que não envolvem executar comandos.

                COMMAND:
                - Ligar ou desligar dispositivos inteligentes.
                - Alterar volume de dispositivos.
                - Alterar temperatura.
                - Controlar TV, ar condicionado, luz,
                  ventilador, soundbar etc.

                SPOTIFY:
                - Tocar músicas, artistas e playlists.
                - Pausar ou retomar reprodução.
                - Avançar ou voltar músicas.
                - Controlar reprodução musical no Spotify.

                DESKTOP:
                - Abrir aplicativos instalados no Windows.
                - Fechar aplicativos do Windows.
                - Abrir programas como WhatsApp, VS Code,
                  Spotify, Discord, Telegram e Steam.
                - Controlar operações de aplicativos
                  instalados no computador.

                Exemplos de DESKTOP:
                "Abra meu WhatsApp"
                "Abra o Visual Studio Code"
                "Feche o Discord"
                "Inicie o Spotify"
                "Abra o Telegram"

                Exemplos de COMMAND:
                "Ligue a lâmpada"
                "Desligue a televisão"
                "Aumente a temperatura do ar"

                REGRAS:
                - Classifique pela intenção principal.
                - Comandos de aplicativos do computador
                  devem ser DESKTOP.
                - Comandos de reprodução musical devem ser
                  SPOTIFY, mesmo que mencionem o Spotify.
                - Comandos de dispositivos físicos devem
                  ser COMMAND.
                - Perguntas sobre aplicativos devem ser CHAT.
                - Não execute comandos.
                - Não explique a classificação.

                Responda SOMENTE:
                CHAT
                COMMAND
                SPOTIFY
                DESKTOP
                """
        ));

        messages.add(new GroqMessage("user", message));

        String response = groqService.chat(messages)
                .trim()
                .toUpperCase();

        return Intent.valueOf(response);
    }
}
