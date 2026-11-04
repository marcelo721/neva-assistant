package com.marcelo271.neva_back_end.integrations.spotify.controller;


import com.marcelo271.neva_back_end.integrations.spotify.service.SpotifyPlaybackService;
import org.springframework.http.ResponseEntity;
import org.springframework.web.bind.annotation.*;

@RestController
@RequestMapping("/api/spotify/player")
public class SpotifyPlaybackController {

    private final SpotifyPlaybackService service;

    public SpotifyPlaybackController(SpotifyPlaybackService service) {
        this.service = service;
    }

    @PutMapping("/play/playlist/{playlistId}")
    public ResponseEntity<Void> playPlaylist(@PathVariable String playlistId){
        service.playPlaylist(playlistId);
        return ResponseEntity.noContent().build();
    }

    @PutMapping("/pause")
    public ResponseEntity<Void> pause(){
        service.pause();
        return ResponseEntity.noContent().build();
    }

    @PutMapping("/resume")
    public ResponseEntity<Void> resume(){
        service.resume();
        return ResponseEntity.noContent().build();
    }

    @PutMapping("/previous")
    public ResponseEntity<Void> previous(){
        service.previous();
        return ResponseEntity.noContent().build();
    }

    @GetMapping("/devices")
    public ResponseEntity<Void> listDevices() {
        service.listDevices();
        return ResponseEntity.noContent().build();
    }
}
