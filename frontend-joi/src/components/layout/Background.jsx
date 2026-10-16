export default function Background() {
  return (
    <div className="fixed inset-0 -z-10 overflow-hidden bg-void">
      {/* degradê base: violeta profundo → magenta */}
      <div
        className="absolute inset-0"
        style={{
          background:
            "linear-gradient(180deg, #0b132b 0%, #1a0b3b 35%, #3b1366 62%, #8a1a86 85%, #d800a6 100%)",
        }}
      />
      {/* brilhos difusos */}
      <div className="absolute -top-40 -left-32 h-[32rem] w-[32rem] rounded-full bg-neon/20 blur-3xl" />
      <div className="absolute -bottom-48 -right-24 h-[36rem] w-[36rem] rounded-full bg-pink-500/25 blur-3xl" />
      {/* vinheta nas bordas */}
      <div
        className="absolute inset-0"
        style={{
          background:
            "radial-gradient(ellipse at center, transparent 45%, rgba(5,2,15,0.55) 100%)",
        }}
      />
    </div>
  );
}
