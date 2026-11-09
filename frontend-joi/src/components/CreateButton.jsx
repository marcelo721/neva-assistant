import { useState } from "react";
import { createJoi } from "../api/joiApi";

const STATIC_PAYLOAD = {
  name: "Joi",
  language: "portugues",
  personality: "CASUAL",
};

export default function CreateButton() {
  const [loading, setLoading] = useState(false);
  const [error, setError] = useState(null);
  const [created, setCreated] = useState(null);

  async function handleCreate() {
    setLoading(true);
    setError(null);
    try {
      const result = await createJoi(STATIC_PAYLOAD);
      setCreated(result);
    } catch (e) {
      setError(e.message);
    } finally {
      setLoading(false);
    }
  }

  return (
    <div className="flex flex-col items-center gap-3">
      <button
        onClick={handleCreate}
        disabled={loading}
        className="rounded-full px-8 py-3 font-semibold text-white bg-gradient-to-r from-purple-600 to-pink-500 hover:opacity-90 disabled:opacity-50 transition"
      >
        {loading ? "Criando..." : "Criar JOI"}
      </button>

      {created && (
        <pre className="text-sm text-pink-200">
          {JSON.stringify(created, null, 2)}
        </pre>
      )}
      {error && <p className="text-sm text-red-300">{error}</p>}
    </div>
  );
}
