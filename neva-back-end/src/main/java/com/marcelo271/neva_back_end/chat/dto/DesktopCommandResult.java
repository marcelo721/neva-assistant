package com.marcelo271.neva_back_end.chat.dto;

public record DesktopCommandResult(
        String commandId,
        String action,
        String application,
        boolean success,
        String message
) {
}
