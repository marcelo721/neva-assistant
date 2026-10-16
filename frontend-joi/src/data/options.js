export const DEFAULT_CONFIG = {
    schemaVersion: 1,
    id: 'joi-01',
    language: 'pt-BR',
    personality: 'calm',
}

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
            { value: 'calm', label: 'Calma', hint: 'Voz suave, respostas curtas' },
            { value: 'playful', label: 'Divertida', hint: 'Bem-humorada e informal' },
            { value: 'formal', label: 'Formal', hint: 'Objetiva e profissional' },
        ],
    },
]