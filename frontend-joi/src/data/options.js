export const DEFAULT_CONFIG = {
    language: "pt-BR",
    personality: "JOI",
};

export const STEPS = [
    {
        key: 'language',
        title: 'Idioma',
        subtitle: 'Em que língua a JOI vai falar com você?',
        options: [
            { value: 'pt-BR', label: 'Português (Brasil)' },
            { value: 'en-US', label: 'English (US)' },
            { value: 'es-ES', label: 'Español' },
        ],
    },
    {
        key: 'personality',
        title: 'Personalidade',
        subtitle: 'Como ela deve se comportar?',
        options: [
            { value: 'JOI', label: 'JOI', hint: 'Voz suave, respostas curtas' },
            { value: 'JARVIS', label: 'JARVIS', hint: 'Bem-humorada e informal' },
            { value: 'CASUAL', label: 'CASUAL', hint: 'Objetiva e profissional' },
            { value: 'PROFESSIONAL', label: 'PROFESSIONAL', hint: 'Formal e objetiva' },
            { value: 'SARCASTIC', label: 'Sarcástica', hint: 'Criticamente humorosa' },
            { value: 'GEEK', label: 'Geek', hint: 'Técnica e entusiasta' },
            { value: 'MINIMALIST', label: 'Minimalista', hint: 'Concisa e direta' },
        ],
    },
]