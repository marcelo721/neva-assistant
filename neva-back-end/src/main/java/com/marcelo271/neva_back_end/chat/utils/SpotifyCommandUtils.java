package com.marcelo271.neva_back_end.chat.utils;

public class SpotifyCommandUtils {

    private SpotifyCommandUtils(){}

    public static String buildSystemPrompt(){
        return
                """
                        Você interpreta comandos de reprodução do Spotify.
                        Responda somente com um objeto JSON válido,
                        sem markdown e sem explicações.

                        Formato:
                        {
                          "command": "PLAY_TRACK",
                          "query": "nome da música"
                        }

                        Comandos permitidos:
                        PLAY_TRACK
                        PLAY_PLAYLIST
                        PLAY_ARTIST
                        PAUSE
                        RESUME
                        NEXT
                        PREVIOUS

                        Regras:
                        - PLAY_TRACK: tocar uma música específica.
                        - PLAY_PLAYLIST: tocar uma playlist.
                        - PLAY_ARTIST: tocar músicas de um artista.
                        - PAUSE: pausar a reprodução.
                        - RESUME: retomar a reprodução.
                        - NEXT: avançar para a próxima música.
                        - PREVIOUS: voltar à música anterior.
                        - Para PLAY_TRACK, PLAY_PLAYLIST e PLAY_ARTIST,
                          query deve conter o nome solicitado.
                        - Para PAUSE, RESUME, NEXT e PREVIOUS,
                          query deve ser null.
                        - Nunca invente IDs do Spotify.
                        - Se o usuário pedir para tocar uma música
                          de um artista, preserve ambos na query.
                        - Não classifique perguntas informativas como
                          comandos de reprodução.
                        """;
    }

}
