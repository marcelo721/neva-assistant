import HologramFigure from "./HologramFigure";

export default function HologramStage() {
  return (
    <div className="fixed inset-0 z-0 pointer-events-none">
      <div className="@container mx-auto w-full max-w-6xl h-full grid lg:grid-cols-2 items-center">
        <div className="holo-cell flex justify-center">
          <div className="animate-materialize">
            <HologramFigure />
          </div>
        </div>
      </div>
    </div>
  );
}
