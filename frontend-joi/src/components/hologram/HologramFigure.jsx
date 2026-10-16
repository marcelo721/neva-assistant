const PARTICLES = [
  { x: 40, y: 230, d: "0s", c: "#f472b6" },
  { x: 200, y: 200, d: "1.1s", c: "#a78bfa" },
  { x: 62, y: 120, d: "2.2s", c: "#00ffff" },
  { x: 188, y: 100, d: "3s", c: "#f472b6" },
  { x: 120, y: 250, d: "4s", c: "#f9a8d4" },
  { x: 150, y: 40, d: "1.8s", c: "#00ffff" },
];

export default function HologramFigure() {
  return (
    <div className="w-64 h-80 animate-flicker drop-shadow-[0_0_22px_rgba(244,114,182,0.45)]">
      <svg viewBox="0 0 240 300" className="w-full h-full overflow-visible">
        <defs>
          <radialGradient id="glow" cx="50%" cy="50%" r="50%">
            <stop offset="0%" stopColor="#f472b6" stopOpacity="0.45" />
            <stop offset="100%" stopColor="#f472b6" stopOpacity="0" />
          </radialGradient>
          <radialGradient id="orb" cx="40%" cy="35%" r="70%">
            <stop offset="0%" stopColor="#ffe3f1" />
            <stop offset="45%" stopColor="#ff007f" />
            <stop offset="100%" stopColor="#6a0dad" />
          </radialGradient>
          <linearGradient id="cone" x1="0" y1="1" x2="0" y2="0">
            <stop offset="0%" stopColor="#f472b6" stopOpacity="0.35" />
            <stop offset="100%" stopColor="#a78bfa" stopOpacity="0" />
          </linearGradient>
          <mask id="scan">
            <rect width="240" height="300" fill="white" />
            {Array.from({ length: 40 }).map((_, i) => (
              <rect
                key={i}
                y={70 + i * 4}
                width="240"
                height="1.2"
                fill="black"
                opacity="0.45"
              />
            ))}
          </mask>
        </defs>

        {/* feixe do projetor */}
        <polygon points="70,262 170,262 138,150 102,150" fill="url(#cone)" />

        {/* ondas de voz */}
        {[0, 1.2, 2.4].map((d) => (
          <circle
            key={d}
            cx="120"
            cy="120"
            r="46"
            fill="none"
            stroke="#f9a8d4"
            strokeWidth="1.2"
            className="animate-ripple"
            style={{ animationDelay: `${d}s`, transformOrigin: "120px 120px" }}
          />
        ))}

        {/* halo */}
        <circle
          cx="120"
          cy="120"
          r="54"
          fill="none"
          stroke="#00ffff"
          strokeWidth="0.6"
          opacity="0.4"
        />

        {/* anéis orbitais */}
        <g className="animate-orbit" style={{ transformOrigin: "120px 120px" }}>
          <ellipse
            cx="120"
            cy="120"
            rx="78"
            ry="26"
            fill="none"
            stroke="#a78bfa"
            strokeWidth="1.4"
            strokeDasharray="4 7"
            transform="rotate(-18 120 120)"
          />
        </g>
        <g
          className="animate-orbit-rev"
          style={{ transformOrigin: "120px 120px" }}
        >
          <circle
            cx="120"
            cy="120"
            r="64"
            fill="none"
            stroke="#f472b6"
            strokeWidth="1"
            strokeDasharray="2 9"
            opacity="0.8"
          />
        </g>
        <circle
          cx="120"
          cy="120"
          r="54"
          fill="none"
          stroke="#a78bfa"
          strokeWidth="0.6"
          opacity="0.5"
        />

        {/* esfera */}
        <g
          className="animate-breathe"
          style={{ transformOrigin: "120px 120px" }}
        >
          <circle cx="120" cy="120" r="36" fill="url(#orb)" mask="url(#scan)" />
        </g>

        {/* base do projetor */}
        <ellipse
          cx="120"
          cy="266"
          rx="58"
          ry="9"
          fill="none"
          stroke="#f472b6"
          strokeWidth="1.4"
        />
        <ellipse
          cx="120"
          cy="266"
          rx="38"
          ry="5.5"
          fill="none"
          stroke="#a78bfa"
          strokeWidth="1"
        />
        <ellipse
          cx="120"
          cy="266"
          rx="58"
          ry="9"
          fill="#f472b6"
          opacity="0.12"
        />

        {/* partículas */}
        {PARTICLES.map((p, i) => (
          <circle
            key={i}
            cx={p.x}
            cy={p.y}
            r="1.8"
            fill={p.c}
            className="animate-drift"
            style={{ animationDelay: p.d }}
          />
        ))}
      </svg>
    </div>
  );
}
