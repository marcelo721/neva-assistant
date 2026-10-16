import { useEffect } from 'react'

export default function useScrollProgress() {
    useEffect(() => {
        const root = document.documentElement
        let raf = 0

        const update = () => {
            raf = 0
            const range = window.innerHeight * 0.85
            const t = Math.min(1, Math.max(0, window.scrollY / range))
            root.style.setProperty('--p', (t * t * (3 - 2 * t)).toFixed(4)) // suaviza o início e o fim
        }
        const onScroll = () => {
            if (!raf) raf = requestAnimationFrame(update)
        }

        update()
        window.addEventListener('scroll', onScroll, { passive: true })
        window.addEventListener('resize', onScroll)
        return () => {
            window.removeEventListener('scroll', onScroll)
            window.removeEventListener('resize', onScroll)
            if (raf) cancelAnimationFrame(raf)
        }
    }, [])
}