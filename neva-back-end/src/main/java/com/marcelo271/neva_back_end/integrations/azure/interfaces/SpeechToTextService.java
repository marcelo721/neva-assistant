package com.marcelo271.neva_back_end.integrations.azure.interfaces;


public interface SpeechToTextService {
    String transcribe(byte[] audio);
}
