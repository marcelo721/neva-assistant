export default function NeonButton({
  children,
  variant = "primary",
  ...props
}) {
  const styles =
    variant === "primary"
      ? "border-neon text-neon hover:bg-neon/15 shadow-[0_0_12px_rgba(167,139,250,0.35)]"
      : "border-slate-600 text-slate-400 hover:border-slate-400";
  return (
    <button
      className={`px-6 py-2 border font-display text-lg tracking-widest uppercase transition disabled:opacity-40 disabled:cursor-not-allowed ${styles}`}
      {...props}
    >
      {children}
    </button>
  );
}
