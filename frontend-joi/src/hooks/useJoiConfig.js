import { useState } from 'react'
import { DEFAULT_CONFIG } from '../data/options.js'

export default function useJoiConfig() {
    const [config, setConfig] = useState(DEFAULT_CONFIG)
    const setField = (key, value) => setConfig((c) => ({ ...c, [key]: value }))
    const reset = () => setConfig(DEFAULT_CONFIG)
    return { config, setField, reset }
}