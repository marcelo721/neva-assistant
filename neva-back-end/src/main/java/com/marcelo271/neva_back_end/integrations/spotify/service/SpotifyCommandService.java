package com.marcelo271.neva_back_end.integrations.spotify.service;
import org.springframework.stereotype.Service;

@Service
public class SpotifyCommandService {
    private final SpotifySearchService spotifySearchService;
    private final SpotifyPlaylistService spotifyPlaylistService;
    private final SpotifyPlaybackService spotifyPlaybackService;

    public SpotifyCommandService(SpotifySearchService spotifySearchService,
                                 SpotifyPlaylistService spotifyPlaylistService,
                                 SpotifyPlaybackService spotifyPlaybackService) {
        this.spotifySearchService = spotifySearchService;
        this.spotifyPlaylistService = spotifyPlaylistService;
        this.spotifyPlaybackService = spotifyPlaybackService;
    }

    public String playTrack(String query){
        return spotifySearchService.searchTrack(query)
                .map(trackId -> {spotifyPlaybackService.playTrack(trackId);
                return "tocando " + query;})
                .orElse("Não encontrei a música " + query);
    }

    public String playPlaylist(String playlistName){
        return spotifyPlaylistService.findUserPlaylist(playlistName)
                .map(playlistId -> {
                    spotifyPlaybackService.playPlaylist(playlistId);
                    return "tocando sua playlist " + playlistName;
                }).orElse("Não encontrei sua playlist " + playlistName);
    }

    public String playArtist(String artistName){
        return spotifySearchService.searchArtist(artistName)
                .map(artistId->{
                    return "Encontrei o artista " + artistName + "com ID " + artistId;
                }).orElse("Não encontrei nenhum artista " + artistName);
    }

    public String pause(){
        spotifyPlaybackService.pause();
        return "Reprodução pausada";
    }

    public String resume(){
        spotifyPlaybackService.resume();
        return "Reprodução retomada";
    }

    public String next(){
        spotifyPlaybackService.next();
        return "Próxima música";
    }

    public String previous(){
        spotifyPlaybackService.previous();
        return "Música Anterior";
    }
}
