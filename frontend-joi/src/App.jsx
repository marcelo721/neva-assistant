import Background from "./components/layout/Background";
import Intro from "./components/layout/intro";
import HologramStage from "./components/hologram/HologramStage";
import Wizard from "./components/wizard/Wizard";
import useScrollProgress from "./hooks/useScrollProgress";

export default function App() {
  useScrollProgress();

  return (
    <>
      <Background />
      <HologramStage />
      <main className="relative z-10">
        <Intro />
        <section
          id="config"
          className="snap-start min-h-screen flex items-center"
        >
          <div className="mx-auto w-full max-w-6xl grid lg:grid-cols-2 items-center">
            <div className="hidden lg:block" aria-hidden="true" />
            <div className="flex justify-center px-6 pt-[42vh] pb-16 lg:pt-0 lg:pb-0">
              <Wizard />
            </div>
          </div>
        </section>
      </main>
    </>
  );
}
