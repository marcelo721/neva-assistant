const BASE_URL = "/api/v1/JOI";

// valor do wizard -> texto que o backend espera
const LANGUAGE_MAP = {
    "pt-BR": "portugues",
    "en-US": "ingles",
    "es-ES": "espanhol",
};

export function buildCreatePayload(config) {
    return {
        name: "Joi",
        language: LANGUAGE_MAP[config.language] ?? config.language,
        personality: config.personality,
    };
}

export async function createJoi(config) {
    const res = await fetch(BASE_URL, {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify(buildCreatePayload(config)),
    });

    if (!res.ok) {
        throw new Error(`Erro ao criar JOI (${res.status})`);
    }
    return res.json();
}