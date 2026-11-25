package com.marcelo271.neva_back_end.chat.service;

import com.marcelo271.neva_back_end.ai.config.SentenceSplitter;
import com.marcelo271.neva_back_end.chat.dto.ChatRequest;
import com.marcelo271.neva_back_end.chat.dto.ChatResponse;
import com.marcelo271.neva_back_end.chat.dto.DeviceCommandResponse;
import com.marcelo271.neva_back_end.chat.enums.Intent;
import com.marcelo271.neva_back_end.integrations.azure.interfaces.SpeechToTextService;
import com.marcelo271.neva_back_end.integrations.azure.interfaces.TextToSpeechService;
import com.marcelo271.neva_back_end.integrations.spotify.dto.SpotifyCommand;
import com.marcelo271.neva_back_end.integrations.spotify.service.SpotifyCommandService;
import org.slf4j.Logger;
import org.slf4j.LoggerFactory;
import org.springframework.stereotype.Service;

@Service
public class ChatService {

    private static final Logger log = LoggerFactory.getLogger(ChatService.class);

    private final IntentService intentService;
    private final UserChatService userChatService;
    private final DeviceCommandService deviceCommandService;
    private final TextToSpeechService textToSpeechService;
    private final SpeechToTextService speechToTextService;
    private final SpotifyCommandService spotifyCommandService;
    private final SpotifyCommandParserService spotifyCommandParserService;
    private final SentenceSplitter sentenceSplitter;
    private final DesktopCommandService desktopCommandService;

    public ChatService(IntentService intentService,
                       UserChatService userChatService,
                       DeviceCommandService deviceCommandService,
                       TextToSpeechService textToSpeechService,
                       SpeechToTextService speechToTextService,
                       SpotifyCommandService spotifyCommandService,
                       SpotifyCommandParserService spotifyCommandParserService,
                       SentenceSplitter sentenceSplitter,
                       DesktopCommandService desktopCommandService) {
        this.intentService = intentService;
        this.userChatService = userChatService;
        this.deviceCommandService = deviceCommandService;
        this.textToSpeechService = textToSpeechService;
        this.speechToTextService = speechToTextService;
        this.spotifyCommandService = spotifyCommandService;
        this.spotifyCommandParserService = spotifyCommandParserService;
        this.sentenceSplitter = sentenceSplitter;
        this.desktopCommandService = desktopCommandService;
    }

    public Object process(ChatRequest request) {
        long t0 = System.nanoTime();

        Intent intent = intentService.classify(request.message());
        log.info("[T] classify: {} ms -> {}", ms(t0), intent);

        switch (intent) {
            case COMMAND: {
                DeviceCommandResponse response = deviceCommandService.executeCommand(
                                request.JOIId(),
                                request.message()
                        );

                String result = response.success()
                        ? "Comando enviado com sucesso."
                        : "Não consegui identificar um comando válido para seus dispositivos.";

                textToSpeechService.synthesizeAndStream(
                        request.JOIId(),
                        result
                );
                return response;
            }

            case SPOTIFY: {
                SpotifyCommand command = spotifyCommandParserService.parse(request.message());
                String result = executeSpotifyCommand(command);
                log.info("[T] spotify pronto: {} ms", ms(t0));

                textToSpeechService.synthesizeAndStream(request.JOIId(), result);
                return new ChatResponse(result);
            }

            case CHAT: {
                // O LLM gera em streaming; cada frase completa vai direto para o TTS,
                // então a primeira frase já é falada enquanto o resto ainda está sendo gerado.
                StringBuilder fullText = new StringBuilder();

                Iterable<String> sentences = sentenceSplitter
                        .split(userChatService.chatStream(request))
                        .doOnNext(s -> {
                            if (fullText.length() == 0) {
                                log.info("[T] primeira frase pronta: {} ms", ms(t0));
                            }
                            fullText.append(s).append(' ');
                        })
                        .toIterable();

                textToSpeechService.speakStream(request.JOIId(), sentences);

                log.info("[T] chat + TTS concluídos: {} ms", ms(t0));
                return new ChatResponse(fullText.toString().trim());
            }
            case DESKTOP: {
                String result = desktopCommandService.executeCommand(
                        request.JOIId(),
                        request.message()
                );

                textToSpeechService.synthesizeAndStream(
                        request.JOIId(),
                        result
                );

                return new ChatResponse(result);
            }

            default:
                throw new IllegalStateException("Intenção não suportada: " + intent);
        }
    }

    public String processSpeechToText(byte[] audio) {
        return speechToTextService.transcribe(audio);
    }

    private String executeSpotifyCommand(SpotifyCommand command) {
        return switch (command.getCommand()) {
            case "PLAY_TRACK"    -> spotifyCommandService.playTrack(command.getQuery());
            case "PLAY_PLAYLIST" -> spotifyCommandService.playPlaylist(command.getQuery());
            case "PLAY_ARTIST"   -> spotifyCommandService.playArtist(command.getQuery());
            case "PAUSE"         -> spotifyCommandService.pause();
            case "RESUME"        -> spotifyCommandService.resume();
            case "NEXT"          -> spotifyCommandService.next();
            case "PREVIOUS"      -> spotifyCommandService.previous();
            default -> throw new IllegalArgumentException("Comando Spotify não suportado.");
        };
    }

    private static long ms(long t0) {
        return (System.nanoTime() - t0) / 1_000_000;
    }
}