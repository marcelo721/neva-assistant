package com.marcelo271.neva_back_end.integrations.spotify.service;


import com.marcelo271.neva_back_end.integrations.spotify.entity.SpotifyAccount;
import com.marcelo271.neva_back_end.integrations.spotify.repositories.SpotifyAccountRepository;
import org.springframework.http.MediaType;
import org.springframework.stereotype.Service;
import org.springframework.web.reactive.function.client.WebClient;

import java.util.Map;

@Service
public class SpotifyPlaybackService{

    private final SpotifyAccountRepository repository;
    private final WebClient webClient;

    public SpotifyPlaybackService(
            SpotifyAccountRepository repository
    ) {
        this.repository = repository;
        this.webClient = WebClient.builder()
                .baseUrl("https://api.spotify.com/v1")
                .build();
    }

    private SpotifyAccount getAccount(){
        return repository.findFirstByOrderByIdAsc().
                orElseThrow(()-> new IllegalStateException("Account not found!"));

    }

    public void playPlaylist(String playlistId){
        SpotifyAccount account = getAccount();

        String playlistUri = "spotify:playlist:" + playlistId;
        webClient
                .put()
                .uri("/me/player/play")
                .headers(httpHeaders -> httpHeaders.setBearerAuth(account.getAccessToken()))
                .contentType(MediaType.APPLICATION_JSON)
                .bodyValue(Map.of("context_uri", playlistUri))
                .retrieve()
                .toBodilessEntity()
                .block();
    }


    public void playTrack(String trackId) {
        if (trackId == null || trackId.isBlank()) {
            throw new IllegalArgumentException("ID da faixa inválido.");
        }

        SpotifyAccount account = getAccount();
        String trackUri = "spotify:track:" + trackId;

        try {
            webClient.put()
                    .uri("/me/player/play")
                    .headers(headers ->
                            headers.setBearerAuth(account.getAccessToken()))
                    .contentType(MediaType.APPLICATION_JSON)
                    .bodyValue(Map.of(
                            "uris", new String[]{trackUri}
                    ))
                    .retrieve()
                    .toBodilessEntity()
                    .block();

            System.out.println("Solicitada reprodução: " + trackUri);

        } catch (org.springframework.web.reactive.function.client
                         .WebClientResponseException e) {
            System.err.println("Status Spotify: " + e.getStatusCode());
            System.err.println("Resposta Spotify: "
                    + e.getResponseBodyAsString());
            throw e;
        }
    }


    public void pause(){
        SpotifyAccount account = getAccount();
        webClient
                .put()
                .uri("/me/player/pause")
                .headers(httpHeaders -> httpHeaders.setBearerAuth(account.getAccessToken()))
                .retrieve()
                .toBodilessEntity()
                .block();
    }

    public void resume(){
        SpotifyAccount account = getAccount();

        webClient
                .put()
                .uri("/me/player/play")
                .headers(httpHeaders -> httpHeaders.setBearerAuth(account.getAccessToken()))
                .retrieve()
                .toBodilessEntity()
                .block();
      }
    public void next() {
        SpotifyAccount account = getAccount();

        webClient.post()
                .uri("/me/player/next")
                .headers(headers ->
                        headers.setBearerAuth(account.getAccessToken()))
                .retrieve()
                .toBodilessEntity()
                .block();
    }

    public void previous() {
        SpotifyAccount account = getAccount();

        webClient.post()
                .uri("/me/player/previous")
                .headers(headers ->
                        headers.setBearerAuth(account.getAccessToken()))
                .retrieve()
                .toBodilessEntity()
                .block();
    }


    public void listDevices() {
        SpotifyAccount account = getAccount();

        String response = webClient.get()
                .uri("/me/player/devices")
                .headers(headers ->
                        headers.setBearerAuth(account.getAccessToken()))
                .retrieve()
                .bodyToMono(String.class)
                .block();

        System.out.println("Dispositivos Spotify: " + response);
    }

}