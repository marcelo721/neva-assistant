package com.marcelo271.neva_back_end.ai.config;

import org.springframework.stereotype.Component;
import reactor.core.publisher.Flux;

import java.util.ArrayList;
import java.util.List;

@Component
public class SentenceSplitter {

    public Flux<String> split(Flux<String> deltas) {
        return Flux.defer(() -> {
            StringBuilder buf = new StringBuilder();

            Flux<String> body = deltas.concatMapIterable(d -> {
                buf.append(d);
                List<String> out = new ArrayList<>();
                int idx;
                while ((idx = endOfSentence(buf)) >= 0) {
                    out.add(buf.substring(0, idx + 1).trim());
                    buf.delete(0, idx + 1);
                }
                return out;
            });

            Flux<String> tail = Flux.defer(() -> {
                String rest = buf.toString().trim();
                return rest.isEmpty() ? Flux.empty() : Flux.just(rest);
            });

            return body.concatWith(tail);
        });
    }

    private int endOfSentence(StringBuilder b) {
        for (int i = 15; i < b.length() - 1; i++) {   // frase mínima ~15 chars
            char c = b.charAt(i);
            if ((c == '.' || c == '!' || c == '?' || c == '\n')
                    && Character.isWhitespace(b.charAt(i + 1))) return i;
        }
        return -1;
    }
}