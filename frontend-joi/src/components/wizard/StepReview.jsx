import { useState } from "react";
import NeonButton from "../ui/NeonButton";
import { createJoi, buildCreatePayload } from "../../api/joiApi";

export default function StepReview({ config }) {
  const [state, setState] = useState({ status: "idle", error: null });

  const start = async () => {
    setState({ status: "sending", error: null });
    try {
      await createJoi(config);
      setState({ status: "done", error: null });
    } catch (e) {
      setState({ status: "error", error: e.message });
    }
  };

  return (
    <div>
      <h2 className="font-display text-3xl tracking-wider text-slate-100">
        Revisão
      </h2>
      <p className="text-slate-400 mb-4">
        Esta é a configuração que será enviada ao backend.
      </p>
      <pre className="font-mono text-sm text-neon bg-black/40 border border-slate-700 p-4 overflow-x-auto">
        {JSON.stringify(buildCreatePayload(config), null, 2)}
      </pre>
      <div className="mt-5">
        <NeonButton onClick={start} disabled={state.status === "sending"}>
          {state.status === "sending" ? "Iniciando..." : "Iniciar JOI"}
        </NeonButton>
      </div>
      {state.status === "done" && (
        <p className="mt-4 text-joi">JOI iniciada.</p>
      )}
      {state.status === "error" && (
        <p className="mt-4 text-red-400">{state.error}</p>
      )}
    </div>
  );
}
