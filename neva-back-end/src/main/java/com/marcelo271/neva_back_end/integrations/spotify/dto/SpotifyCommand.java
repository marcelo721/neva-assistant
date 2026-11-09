package com.marcelo271.neva_back_end.integrations.spotify.dto;

public class SpotifyCommand {

    private String command;
    private  String query;

    public SpotifyCommand() {
    }

    public SpotifyCommand(
            String command,
            String query
    ) {
        this.command = command;
        this.query = query;
    }

    public String getCommand() {
        return command;
    }

    public void setCommand(String command) {
        this.command = command;
    }

    public String getQuery() {
        return query;
    }

    public void setQuery(String query) {
        this.query = query;
    }
}
