package com.marcelo271.neva_back_end.chat.service;


import com.marcelo271.neva_back_end.chat.dto.ChatRequest;
import com.marcelo271.neva_back_end.chat.dto.ChatResponse;
import com.marcelo271.neva_back_end.chat.enums.Intent;
import com.marcelo271.neva_back_end.integrations.azure.interfaces.SpeechToTextService;
import com.marcelo271.neva_back_end.integrations.azure.interfaces.TextToSpeechService;
import com.marcelo271.neva_back_end.integrations.azure.service.AzureSpeechToTextService;
import com.marcelo271.neva_back_end.integrations.spotify.dto.SpotifyCommand;
import com.marcelo271.neva_back_end.integrations.spotify.service.SpotifyCommandService;
import org.springframework.stereotype.Service;

@Service
public class ChatService {

    private final IntentService intentService;
    private final UserChatService userChatService;
    private final DeviceCommandService deviceCommandService;
    private final TextToSpeechService textToSpeechService;
    private final SpeechToTextService speechToTextService;
    private final SpotifyCommandService spotifyCommandService;
    private final SpotifyCommandParserService spotifyCommandParserService;

    public ChatService(IntentService intentService, UserChatService userChatService,
                       DeviceCommandService deviceCommandService,
                       TextToSpeechService textToSpeechService,
                       SpeechToTextService speechToTextService,
                       SpotifyCommandService spotifyCommandService,
                       SpotifyCommandParserService spotifyCommandParserService) {
        this.intentService = intentService;
        this.userChatService = userChatService;
        this.deviceCommandService = deviceCommandService;
        this.textToSpeechService = textToSpeechService;
        this.speechToTextService = speechToTextService;
        this.spotifyCommandService = spotifyCommandService;
        this.spotifyCommandParserService = spotifyCommandParserService;
    }

    public Object process(ChatRequest request) {
        Intent intent = intentService.classify(request.message());

        switch (intent) {
            case COMMAND:
                return deviceCommandService.executeCommand(
                        request.JOIId(),
                        request.message()
                );

            case SPOTIFY: {
                SpotifyCommand command = spotifyCommandParserService.parse(
                        request.message()
                );

                String result = executeSpotifyCommand(command);

                textToSpeechService.synthesizeAndStream(
                        request.JOIId(),
                        result
                );

                return new ChatResponse(result);
            }

            case CHAT: {
                ChatResponse response = userChatService.chat(request);

                textToSpeechService.synthesizeAndStream(
                        request.JOIId(),
                        response.message()
                );

                return response;
            }

            default:
                throw new IllegalStateException(
                        "Intenção não suportada: " + intent
                );
        }
    }

    public String processSpeechToText(byte[] audio) {
        return speechToTextService.transcribe(audio);
    }

    private String executeSpotifyCommand(SpotifyCommand command) {
        return switch (command.getCommand()) {
            case "PLAY_TRACK" ->
                    spotifyCommandService.playTrack(command.getQuery());

            case "PLAY_PLAYLIST" ->
                    spotifyCommandService.playPlaylist(command.getQuery());

            case "PLAY_ARTIST" ->
                    spotifyCommandService.playArtist(command.getQuery());

            case "PAUSE" ->
                    spotifyCommandService.pause();

            case "RESUME" ->
                    spotifyCommandService.resume();

            case "NEXT" ->
                    spotifyCommandService.next();

            case "PREVIOUS" ->
                    spotifyCommandService.previous();

            default ->
                    throw new IllegalArgumentException(
                            "Comando Spotify não suportado."
                    );
        };
    }
}
