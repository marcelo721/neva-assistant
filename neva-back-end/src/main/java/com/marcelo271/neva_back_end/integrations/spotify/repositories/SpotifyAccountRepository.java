package com.marcelo271.neva_back_end.integrations.spotify.repositories;


import com.marcelo271.neva_back_end.integrations.spotify.entity.SpotifyAccount;
import org.springframework.data.jpa.repository.JpaRepository;
import org.springframework.stereotype.Repository;

import java.util.Optional;

@Repository
public interface SpotifyAccountRepository extends JpaRepository<SpotifyAccount, Long> {
    Optional<SpotifyAccount> findBySpotifyUserId(String spotifyUserId);
    Optional<SpotifyAccount> findFirstByOrderByIdAsc();
}
