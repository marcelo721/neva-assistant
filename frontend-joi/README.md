# JOI — Voice Assistant Frontend 💜

<p align="center">
  <strong>Interface web para configurar e iniciar a JOI.</strong>
</p>

<p align="center">
  <img src="https://img.shields.io/badge/React-Frontend-61DAFB?style=for-the-badge&logo=react&logoColor=black" alt="React">
  <img src="https://img.shields.io/badge/Vite-Build%20Tool-646CFF?style=for-the-badge&logo=vite&logoColor=white" alt="Vite">
  <img src="https://img.shields.io/badge/Tailwind%20CSS-4-38BDF8?style=for-the-badge&logo=tailwindcss&logoColor=white" alt="Tailwind CSS">
  <img src="https://img.shields.io/badge/JavaScript-ES%20Modules-F7DF1E?style=for-the-badge&logo=javascript&logoColor=black" alt="JavaScript">
</p>

---

## 🧠 About

This is the **web interface of JOI**, the intelligent voice assistant built around an ESP32 device and a Java/Spring backend.

Through this interface the user chooses how JOI should behave (language, personality and other parameters) and then **starts the assistant**. The choices are sent to the backend as a JSON configuration, which replaces the backend's default configuration for that JOI instance.

The visual identity is inspired by a neon, rainy, cyberpunk atmosphere: a violet-to-magenta gradient, a holographic projection and a voice-first feel.

```text
                 ┌──────────────────────┐
                 │   JOI Frontend       │
                 │   React + Vite       │
                 └──────────┬───────────┘
                            │
                      REST (JSON)
                            │
                            ▼
                 ┌──────────────────────┐
                 │     JOI Backend      │
                 │     Java / Spring    │
                 └──────────┬───────────┘
                            │
                           MQTT
                            │
                            ▼
                 ┌──────────────────────┐
                 │      JOI Device      │
                 │         ESP32        │
                 └──────────────────────┘
```

---

## ✨ Features

- 🌌 Scroll-driven single page experience (welcome screen → configuration)
- 🔮 Animated holographic orb that moves and scales as the page scrolls
- 🧭 Step-by-step configuration wizard
- 📄 Review screen showing the exact JSON sent to the backend
- 🚀 JOI start flow with initialization status screen
- 🧪 Mock mode, so the interface works without the backend running
- 🧩 Modular components, hooks and an isolated API layer
- 📦 Production build served by the Spring Boot static resources

---

## 🛠️ Technologies

| Technology       | Purpose                                |
| ---------------- | -------------------------------------- |
| **React**        | Component-based interface              |
| **Vite**         | Dev server and production bundler      |
| **Tailwind CSS** | Utility-first styling and theme tokens |
| **ESLint**       | Code quality                           |
| **npm**          | Package management                     |

---

## 🏗️ Architecture

The page has two sections. A fixed hologram layer sits behind them and reacts to the scroll position.

```text
┌──────────────────────────────┐
│  Section 1 — Intro           │   "Welcome to the JOI system"
│  Hologram centered, large    │
└──────────────┬───────────────┘
               │  scroll
               ▼
┌──────────────────────────────┐
│  Section 2 — Configuration   │   Wizard on the right
│  Hologram on the left, small │
└──────────────────────────────┘
```

### Scroll animation

1. The `useScrollProgress` hook measures the scroll and writes a value from `0` to `1` into the CSS variable `--p`, without re-rendering React.
2. The hologram position and scale are calculated in CSS from `--p`.
3. The intro text fades out as `--p` grows.

### Wizard flow

```text
Language ──► Personality ──► Review ──► Start JOI ──► Status screen
                                │
                                ▼
                       POST configuration (JSON)
```

---

## 📂 Project Structure

```text
frontend-joi/
├── public/                    # Static files copied as they are
├── src/
│   ├── api/
│   │   └── joiApi.js          # All backend calls (real + mock)
│   │
│   ├── components/
│   │   ├── layout/
│   │   │   ├── Background.jsx
│   │   │   └── Intro.jsx
│   │   ├── hologram/
│   │   │   ├── HologramFigure.jsx
│   │   │   └── HologramStage.jsx
│   │   ├── wizard/
│   │   │   ├── Wizard.jsx
│   │   │   ├── StepIndicator.jsx
│   │   │   ├── StepSelect.jsx
│   │   │   ├── StepReview.jsx
│   │   │   └── StartingScreen.jsx
│   │   └── ui/
│   │       ├── NeonButton.jsx
│   │       └── OptionCard.jsx
│   │
│   ├── data/
│   │   └── options.js         # Steps and options (temporary, until the backend provides them)
│   │
│   ├── hooks/
│   │   ├── useJoiConfig.js    # Wizard choices
│   │   ├── useJoiStatus.js    # Polling of the initialization status
│   │   └── useScrollProgress.js
│   │
│   ├── App.jsx
│   ├── main.jsx
│   └── index.css              # Tailwind + theme tokens + animations
│
├── index.html
├── vite.config.js
├── eslint.config.js
└── package.json
```

---

## 📄 Configuration Payload

The wizard builds a JSON document that works like a configuration file for JOI:

```json
{
  "schemaVersion": 1,
  "id": "joi-01",
  "language": "pt-BR",
  "personality": "calm"
}
```

The backend keeps a **default configuration**. When it receives the payload from the interface, it uses the one sent by the site.

### Planned endpoints

> These routes are the proposed contract between frontend and backend and may change while the integration is defined.

| Method | Route                  | Description                                   |
| ------ | ---------------------- | --------------------------------------------- |
| `GET`  | `/api/joi/options`     | Available languages, personalities and voices |
| `GET`  | `/api/joi/defaults`    | Default configuration                         |
| `POST` | `/api/joi`             | Creates and initializes a JOI                 |
| `PUT`  | `/api/joi/{id}/config` | Updates the configuration                     |
| `GET`  | `/api/joi/{id}/status` | `starting`, `ready` or `error`                |

---

## ▶️ Running

### Requirements

- Node.js 20 or newer
- npm

### Development

```bash
cd frontend-joi
npm install
npm run dev
```

The interface runs at `http://localhost:5173`.

### Backend integration in development

The Vite dev server forwards every `/api` request to the Spring backend (`http://localhost:8080`), so no CORS configuration is needed.

## 🎨 Design Language

| Token            | Usage                                       |
| ---------------- | ------------------------------------------- |
| `void` `#0b0618` | Page base color                             |
| `neon` `#a78bfa` | User choices, borders, interactive elements |
| `joi`            | Pink accent for JOI's presence              |

- Violet-to-magenta background gradient with soft glows and a vignette
- Holographic orb with orbital rings, voice ripples and a projector base
- Display font: Rajdhani · Body font: IBM Plex Sans · Code font: IBM Plex Mono

---

## 🗺️ Roadmap

### Interface

- [x] Project setup (React, Vite, Tailwind)
- [x] Themed visual identity
- [x] Holographic orb
- [x] Scroll-driven intro
- [x] Configuration wizard
- [x] Review screen with JSON preview

### Integration

- [ ] Load options from the backend (`/options`)
- [ ] Create JOI through the real endpoint
- [ ] Real initialization status
- [ ] Field-level validation errors from the backend
- [ ] Build served by Spring Boot

### Future

- [ ] Hologram reacting to JOI's state
- [ ] More configuration parameters (voice and others)
- [ ] Spotify connection step
- [ ] Reconfiguration of a running JOI
- [ ] Responsive polish for small screens
- [ ] Accessibility review (keyboard and reduced motion)

---

## 👨‍💻 Author

**Gustavo Henrique da Silva**

Computer Engineering student at **Universidade Federal do Ceará — UFC**.

Responsible for the JOI frontend, working together with the backend team.

---
