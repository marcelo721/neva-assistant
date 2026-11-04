package com.marcelo271.neva_back_end.integrations.spotify.service;


import com.marcelo271.neva_back_end.integrations.spotify.config.SpotifyConfig;
import com.marcelo271.neva_back_end.integrations.spotify.dto.SpotifyTokenResponse;
import com.marcelo271.neva_back_end.integrations.spotify.entity.SpotifyAccount;
import com.marcelo271.neva_back_end.integrations.spotify.repositories.SpotifyAccountRepository;
import org.springframework.http.MediaType;
import org.springframework.stereotype.Service;
import org.springframework.util.LinkedMultiValueMap;
import org.springframework.util.MultiValueMap;
import org.springframework.web.reactive.function.client.WebClient;
import org.springframework.web.util.UriComponentsBuilder;

import java.nio.charset.StandardCharsets;
import java.time.Instant;
import java.util.Base64;

@Service
public class SpotifyAuthService{

    private final SpotifyConfig config;
    private final SpotifyAccountRepository repository;
    private final WebClient webClient;

    public SpotifyAuthService(SpotifyConfig spotifyConfig,
                              SpotifyAccountRepository repository,
                              WebClient webClient) {
        this.config = spotifyConfig;
        this.repository = repository;
        this.webClient = webClient;
    }

    public String buildAuthorizationUrl() {

        String scope = String.join(" ",
                "user-read-private",
                "user-read-playback-state",
                "user-modify-playback-state",
                "playlist-read-private"
        );

        return UriComponentsBuilder
                .fromUriString("https://accounts.spotify.com/authorize")
                .queryParam("client_id", config.getClientId())
                .queryParam("response_type", "code")
                .queryParam("redirect_uri", config.getRedirectUri())
                .queryParam("scope", scope)
                .build()
                .toUriString();
    }

    public void handleCallback(String code) {
        String credentials = config.getClientId() + ":"
                + config.getClientSecret();
        String encodedCredentials = Base64.getEncoder().
                encodeToString(credentials.getBytes(StandardCharsets.UTF_8));

        MultiValueMap<String, String> formData = new LinkedMultiValueMap<>();
        formData.add("grant_type", "authorization_code");
        formData.add("code", code);
        formData.add("redirect_uri", config.getRedirectUri());

        SpotifyTokenResponse tokenResponse = webClient
                .post()
                .uri("https://accounts.spotify.com/api/token")
                .contentType(MediaType.APPLICATION_FORM_URLENCODED)
                .header("Authorization", "Basic " + encodedCredentials)
                .bodyValue(formData)
                .retrieve()
                .bodyToMono(SpotifyTokenResponse.class)
                .block();

        if (tokenResponse == null){
            throw  new IllegalStateException("o spotify n retornou os tokens");
        }
        saveSpotifyAccount(tokenResponse);
    }

    private void saveSpotifyAccount(SpotifyTokenResponse tokenResponse){
        SpotifyAccount account = repository.findFirstByOrderByIdAsc().orElseGet(SpotifyAccount::new);
        account.setAccessToken(tokenResponse.getAccessToken());

        if (tokenResponse.getRefreshToken() != null){
            account.setRefreshToken(tokenResponse.getRefreshToken());
        }

        account.setExpiresAt(Instant.now().plusSeconds(tokenResponse.getExpiresIn()));
        String spotifyUserId = getSpotifyUserId(tokenResponse.getAccessToken());
        account.setSpotifyUserId(spotifyUserId);
        repository.save(account);
    }

    private String getSpotifyUserId(String accessToken){
        return webClient
                .get()
                .uri("https://api.spotify.com/v1/me")
                .headers(headers-> headers.setBearerAuth(accessToken))
                .retrieve()
                .bodyToMono(SpotifyMeResponse.class)
                .map(SpotifyMeResponse::getId)
                .block();
    }

    private static class SpotifyMeResponse {
        private String id;
        public String getId() {
            return id;
        }
        public void setId(String id) {
            this.id = id;
        }
}   }
