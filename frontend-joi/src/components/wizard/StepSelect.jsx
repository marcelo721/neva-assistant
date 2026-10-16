import OptionCard from "../ui/OptionCard";

export default function StepSelect({ step, value, onChange }) {
  return (
    <div>
      <h2 className="font-display text-3xl tracking-wider text-slate-100">
        {step.title}
      </h2>
      <p className="text-slate-400 mb-5">{step.subtitle}</p>
      <div className="grid gap-3">
        {step.options.map((o) => (
          <OptionCard
            key={o.value}
            label={o.label}
            hint={o.hint}
            selected={value === o.value}
            onClick={() => onChange(step.key, o.value)}
          />
        ))}
      </div>
    </div>
  );
}
