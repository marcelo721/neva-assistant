const BASE = '/api/joi'

async function request(path, options = {}) {
    const res = await fetch(`${BASE}${path}`, {
        headers: { 'Content-Type': 'application/json' },
        ...options,
    })
    if (!res.ok) {
        const body = await res.json().catch(() => ({}))
        throw new Error(body.message || `conecta no backend ai`)
    }
    return res.json()
}

export const getOptions = () => request('/options')
export const createJoi = (config) =>
    request('', { method: 'POST', body: JSON.stringify(config) })
export const getStatus = (id) => request(`/${id}/status`)