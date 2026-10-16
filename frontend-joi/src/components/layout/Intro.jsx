import NeonButton from "../ui/NeonButton";

export default function Intro() {
  const goToConfig = () =>
    document.getElementById("config")?.scrollIntoView({ behavior: "smooth" });

  return (
    <section className="snap-start h-screen">
      <div
        className="h-full flex flex-col items-center justify-between text-center px-6 py-12 lg:py-16"
        style={{
          opacity: "calc(1 - var(--p, 0) * 1.8)",
          transform: "translateY(calc(var(--p, 0) * -40px))",
        }}
      >
        <header className="animate-rise" style={{ animationDelay: "0.2s" }}>
          <p className="font-mono text-xs tracking-[0.4em] text-neon mb-3">
            // SISTEMA JOI
          </p>
          <h1
            className="font-display text-5xl lg:text-7xl tracking-widest text-white"
            style={{ textShadow: "0 0 28px rgba(255,0,127,0.45)" }}
          >
            Bem-vindo ao sistema JOI
          </h1>
        </header>

        <div className="animate-rise max-w-md" style={{ animationDelay: "2s" }}>
          <p className="text-slate-300 mb-6">
            Olá! Eu sou a JOI. Antes de começarmos, vamos ajustar do seu jeito
            como eu falo e me comporto. Leva só um minutinho.
          </p>
          <NeonButton onClick={goToConfig}>Começar</NeonButton>
          <p className="mt-5 font-mono text-xs text-slate-400 animate-bounce">
            ↓ ou role para configurar
          </p>
        </div>
      </div>
    </section>
  );
}
