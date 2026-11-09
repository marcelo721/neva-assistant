package com.marcelo271.neva_back_end.integrations.spotify.service;
import com.marcelo271.neva_back_end.integrations.spotify.entity.SpotifyAccount;
import com.marcelo271.neva_back_end.integrations.spotify.repositories.SpotifyAccountRepository;
import org.springframework.stereotype.Service;
import org.springframework.web.reactive.function.client.WebClient;
import tools.jackson.databind.JsonNode;
import tools.jackson.databind.ObjectMapper;

import java.util.ArrayList;
import java.util.Comparator;
import java.util.List;
import java.util.Optional;

@Service
public class SpotifySearchService {

    private final WebClient webClient;
    private final ObjectMapper objectMapper;
    private final SpotifyAccountRepository repository;

    public SpotifySearchService(SpotifyAccountRepository repository,
                                ObjectMapper objectMapper) {

        this.repository = repository;
        this.objectMapper = objectMapper;
        this.webClient = WebClient.builder().baseUrl("https://api.spotify.com/v1").build();
    }

    private SpotifyAccount getAccount(){
        return repository.findFirstByOrderByIdAsc()
                .orElseThrow(()-> new IllegalStateException("Nenhuma conta do spotify encontrada"));
    }


    public Optional<String> searchTrack(String query) {
        if (query == null || query.isBlank()) {
            return Optional.empty();
        }

        SpotifyAccount account = getAccount();

        JsonNode response = webClient.get()
                .uri(uriBuilder -> uriBuilder
                        .path("/search")
                        .queryParam("q", query)
                        .queryParam("type", "track")
                        .queryParam("limit", 10)
                        .build())
                .headers(headers ->
                        headers.setBearerAuth(account.getAccessToken()))
                .retrieve()
                .bodyToMono(JsonNode.class)
                .block();

        if (response == null) {
            return Optional.empty();
        }

        JsonNode items = response.path("tracks").path("items");

        if (!items.isArray() || items.isEmpty()) {
            return Optional.empty();
        }

        String normalizedQuery = normalize(query);
        List<JsonNode> tracks = new ArrayList<>();
        items.forEach(tracks::add);

        return tracks.stream()
                .filter(track -> !track.path("id").asText().isBlank())
                .max(Comparator.comparingInt(track -> {
                    String title = normalize(track.path("name").asText());
                    String artists = normalize(
                            track.path("artists").toString()
                    );

                    int score = 0;

                    if (title.equals(normalizedQuery)) {
                        score += 100;
                    } else if (title.contains(normalizedQuery)) {
                        score += 30;
                    }

                    if (artists.contains(normalizedQuery)) {
                        score += 20;
                    }

                    String alternativeTerms =
                            "karaoke cover tribute instrumental";

                    for (String term : alternativeTerms.split(" ")) {
                        if (title.contains(term)) {
                            score -= 100;
                        }
                    }

                    JsonNode popularity = track.get("popularity");
                    if (popularity != null && popularity.canConvertToInt()) {
                        score += popularity.asInt() / 10;
                    }

                    return score;
                }))
                .map(track -> {
                    System.out.println(
                            "Faixa selecionada: "
                                    + track.path("name").asText()
                                    + " - "
                                    + track.path("artists").toString()
                                    + " | ID: "
                                    + track.path("id").asText()
                    );

                    return track.path("id").asText();
                });
    }

    private String normalize(String value) {
        return java.text.Normalizer.normalize(
                        value, java.text.Normalizer.Form.NFD)
                .replaceAll("\\p{M}", "")
                .toLowerCase(java.util.Locale.ROOT)
                .replaceAll("[^a-z0-9 ]", " ")
                .replaceAll("\\s+", " ")
                .trim();
    }


    public Optional<String> searchArtist(String query){
        SpotifyAccount account = getAccount();
        JsonNode response = webClient
                .get()
                .uri(uriBuilder -> uriBuilder
                        .path("/search")
                        .queryParam("q", query)
                        .queryParam("type", "artist")
                        .queryParam("limit",1)
                        .build()
                ).headers(headers-> headers.setBearerAuth(account.getAccessToken()))
                .retrieve()
                .bodyToMono(JsonNode.class)
                .block();

        if (response == null){
            return Optional.empty();
        }
        JsonNode items = response
                .path("artists")
                .path("items");

        if (!items.isArray() || items.isEmpty()){
            return Optional.empty();
        }
        return Optional.of(
                items.get(0).path("id").asString()
        );
    }

    public Optional<String> searchPlaylist(String query){

        SpotifyAccount account = getAccount();
        JsonNode response = webClient
                .get()
                .uri(uriBuilder -> uriBuilder
                        .path("/search")
                        .queryParam("q", query)
                        .queryParam("type", "playlist")
                        .queryParam("limit",1)
                        .build()
                ).headers(headers-> headers.setBearerAuth(account.getAccessToken()))
                .retrieve()
                .bodyToMono(JsonNode.class)
                .block();

        if (response == null){
            return Optional.empty();
        }
        JsonNode items = response
                .path("playlist")
                .path("items");

        if (!items.isArray() || items.isEmpty()){
            return Optional.empty();
        }
        return Optional.of(
                items.get(0).path("id").asString()
        );
    }
}
