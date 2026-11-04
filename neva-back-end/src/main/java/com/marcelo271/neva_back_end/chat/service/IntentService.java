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

    public Intent classify(String message){
        List<GroqMessage> messages = new ArrayList<>();
        messages.add(new GroqMessage(
                "system",
                """
               Classifique a mensagem do usuário em apenas uma das categorias:

               CHAT:
               - perguntas
               - conversa
               - pedidos de informação
               - assuntos que não envolvem controlar dispositivos

               COMMAND:
               - ligar ou desligar dispositivos
               - alterar volume
               - alterar canal
               - alterar temperatura
               - controlar TV, ar condicionado, luz, ventilador, soundbar etc.
               
               SPOTIFY: - tocar uma música, álbum, artista ou playlist 
                        - tocar uma playlist do usuário 
                        - pausar ou retomar a reprodução 
                        - avançar ou voltar uma música 
                        - controlar a reprodução musical pelo Spotify 
                        - comandos como "toque", "coloque", "reproduza", "pause" ou "passe para a próxima", quando se referirem à reprodução do Spotify

                Regras: - Classifique pela intenção principal do usuário. 
                - Pedidos para tocar músicas ou playlists no Spotify devem ser SPOTIFY, não COMMAND. 
                - Perguntas como "quem é Bruno Mars?" devem ser CHAT. 
                - Pedidos como "ligue a televisão" devem ser COMMAND. 
                - Não execute o comando nem explique sua decisão.
                
                
               Responda SOMENTE:
               CHAT
               COMMAND
               SPOTIFY
               """
                ));

        messages.add(new GroqMessage("user", message));
        String response = groqService.chat(messages);
        return Intent.valueOf(response.trim().toUpperCase());
    }
}
