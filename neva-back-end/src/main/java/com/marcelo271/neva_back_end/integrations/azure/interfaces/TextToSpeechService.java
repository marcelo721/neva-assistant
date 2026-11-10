package com.marcelo271.neva_back_end.integrations.azure.interfaces;

public interface TextToSpeechService {
    byte[] synthesize(String text);

    void synthesizeAndStream(Long deviceId, String text);
    void speakStream(Long deviceId, Iterable<String> sentences);

}
