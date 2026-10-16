export default function StepIndicator({ total, current }) {
  return (
    <div className="flex gap-2 mb-6">
      {Array.from({ length: total }).map((_, i) => (
        <div
          key={i}
          className={`h-1 flex-1 ${i <= current ? "bg-neon" : "bg-slate-700"}`}
        />
      ))}
    </div>
  );
}
