export default function OptionCard({ label, hint, selected, onClick }) {
  return (
    <button
      onClick={onClick}
      className={`w-full text-left p-4 border transition ${
        selected
          ? "border-neon bg-neon/10 shadow-[0_0_14px_rgba(167,139,250,0.35)]"
          : "border-slate-700 hover:border-neon/60"
      }`}
    >
      <div className="font-display text-xl tracking-wide text-slate-100">
        {label}
      </div>
      {hint && <div className="text-sm text-slate-400 mt-1">{hint}</div>}
    </button>
  );
}
