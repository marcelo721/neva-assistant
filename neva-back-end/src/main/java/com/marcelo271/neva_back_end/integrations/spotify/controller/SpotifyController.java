package com.marcelo271.neva_back_end.integrations.spotify.controller;


import com.marcelo271.neva_back_end.integrations.spotify.service.SpotifyAuthService;
import org.springframework.http.ResponseEntity;
import org.springframework.web.bind.annotation.GetMapping;
import org.springframework.web.bind.annotation.RequestMapping;
import org.springframework.web.bind.annotation.RequestParam;
import org.springframework.web.bind.annotation.RestController;
import org.springframework.web.servlet.view.RedirectView;

@RestController
@RequestMapping("/api/spotify")
public class SpotifyController {

    private final SpotifyAuthService authService;

    public SpotifyController(SpotifyAuthService service) {
        this.authService = service;
    }

    @GetMapping("/connect")
    public RedirectView connect() {
        return new RedirectView(authService.buildAuthorizationUrl());
    }

    @GetMapping("/callback")
    public ResponseEntity<String> callback(
            @RequestParam(required = false) String code,
            @RequestParam(required = false) String error
    ) {

        if (error != null) {
            return ResponseEntity.badRequest()
                    .body("Spotify não autorizou a conexão. Erro: " + error);
        }

        if (code == null || code.isBlank()) {
            return ResponseEntity.badRequest()
                    .body("Spotify não retornou o código de autorização.");
        }

        authService.handleCallback(code);

        return ResponseEntity.ok("Spotify conectado com sucesso!");

    }


}
