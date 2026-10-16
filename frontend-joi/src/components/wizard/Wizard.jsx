import { useState } from "react";
import { STEPS } from "../../data/options.js";
import useJoiConfig from "../../hooks/useJoiConfig";
import NeonButton from "../ui/NeonButton";
import StepIndicator from "./StepIndicator";
import StepSelect from "./StepSelect";
import StepReview from "./StepReview";

export default function Wizard() {
  const { config, setField } = useJoiConfig();
  const [index, setIndex] = useState(0);
  const total = STEPS.length + 1; // passos de escolha + revisão
  const isReview = index === STEPS.length;

  return (
    <div className="w-full max-w-md">
      <StepIndicator total={total} current={index} />

      {isReview ? (
        <StepReview config={config} />
      ) : (
        <StepSelect
          step={STEPS[index]}
          value={config[STEPS[index].key]}
          onChange={setField}
        />
      )}

      <div className="flex justify-between mt-8">
        <NeonButton
          variant="ghost"
          disabled={index === 0}
          onClick={() => setIndex(index - 1)}
        >
          Voltar
        </NeonButton>
        {!isReview && (
          <NeonButton onClick={() => setIndex(index + 1)}>Avançar</NeonButton>
        )}
      </div>
    </div>
  );
}
