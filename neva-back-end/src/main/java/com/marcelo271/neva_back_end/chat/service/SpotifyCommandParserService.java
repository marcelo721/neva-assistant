package com.marcelo271.neva_back_end.chat.service;


import com.marcelo271.neva_back_end.ai.Dto.GroqMessage;
import com.marcelo271.neva_back_end.ai.service.GroqService;
import com.marcelo271.neva_back_end.chat.utils.SpotifyCommandUtils;
import com.marcelo271.neva_back_end.integrations.spotify.dto.SpotifyCommand;
import org.springframework.stereotype.Service;
import tools.jackson.databind.ObjectMapper;

import java.awt.*;
import java.util.List;

@Service
public class SpotifyCommandParserService {


    private final GroqService groqService;
    private final ObjectMapper objectMapper;

    public SpotifyCommandParserService(GroqService groqService, ObjectMapper objectMapper) {
        this.groqService = groqService;
        this.objectMapper = objectMapper;
    }

    public SpotifyCommand parse(String message){

        List<GroqMessage> messages = List.of(
                new GroqMessage(
                        "system",
                        SpotifyCommandUtils.buildSystemPrompt()
                ),
                new GroqMessage("user", message)
        );

        String response = groqService.chat(messages);
            SpotifyCommand command = objectMapper.
                    readValue(response.trim(), SpotifyCommand.class);
            validate(command);
            return command;
    }

    private void validate(SpotifyCommand command){
        if (command == null || command.getCommand() == null)
            throw  new IllegalArgumentException("Comando ausente");

        switch (command.getCommand()){
            case "PLAY_TRACK", "PLAY_PLAYLIST", "PLAY_ARTIST" -> {
                if (command.getQuery() ==  null || command.getQuery().isBlank()){
                    throw new IllegalArgumentException("O nome da música " +
                            "ou do artista não foi encontrado");

                }
            }
            case "PAUSE", "RESUME", "NEXT", "PREVIOUS" ->{
            }
            default -> throw new IllegalArgumentException(
                    "Comando Spotify não permitido."
            );
        }

    }
}
