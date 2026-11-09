package com.marcelo271.neva_back_end.integrations.spotify.service;

import com.marcelo271.neva_back_end.integrations.spotify.entity.SpotifyAccount;
import com.marcelo271.neva_back_end.integrations.spotify.repositories.SpotifyAccountRepository;
import org.springframework.stereotype.Service;
import org.springframework.web.reactive.function.client.WebClient;
import tools.jackson.databind.JsonNode;

import java.text.Normalizer;
import java.util.Optional;

@Service
public class SpotifyPlaylistService {

    private final SpotifyAccountRepository repository;
    private final WebClient webClient;

    public SpotifyPlaylistService(SpotifyAccountRepository repository) {
        this.repository = repository;
        this.webClient = WebClient.builder().baseUrl("https://api.spotify.com/v1").build();
    }

    private SpotifyAccount getAccount(){
        return repository.findFirstByOrderByIdAsc().
                orElseThrow(()-> new IllegalStateException("Account not found!"));

    }

    public Optional<String> findUserPlaylist(String playlistName){
        SpotifyAccount account = getAccount();
        int  offset = 0;
        int  limit = 50;
        while(true){

            int currentOffset = offset;
            JsonNode response = webClient
                    .get()
                    .uri(uriBuilder -> uriBuilder
                            .path("/me/playlists")
                            .queryParam("limit", limit)
                            .queryParam("offset", currentOffset)
                            .build())
                    .headers(httpHeaders -> httpHeaders.setBearerAuth(account.getAccessToken()))
                    .retrieve()
                    .bodyToMono(JsonNode.class)
                    .block();
            if (response == null){
                return Optional.empty();
            }

            JsonNode items = response.path("items");
            if (!items.isArray()){
                return Optional.empty();
            }
            for (JsonNode playlist : items){
                String name = playlist.path("name").asString();

                if (normalize(name).equals(normalize(playlistName))){
                    return Optional.of(playlist.path("id").asString());
                }
            }
            if (items.size() < limit){
                break;
            }
            offset+= limit;
        }
        return Optional.empty();
    }

    private String normalize(String text){
        if (text == null){
            return "";
        }
        return Normalizer
                .normalize(text, Normalizer.Form.NFD)
                .replaceAll("\\p{M}", "")
                        .trim()
                        .toLowerCase();
    }
}
