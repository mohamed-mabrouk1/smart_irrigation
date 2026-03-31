# 🌱 Smart Irrigation System

An end-to-end IoT irrigation management system that combines real-time sensor monitoring, AI-driven pump scheduling, and remote control. Built with ESP32, FastAPI, PostgreSQL, and XGBoost.

---

## 📸 Dashboard Preview

> Open `dashboard.html` in your browser after starting the server.

---

## 🏗️ Architecture

```
┌─────────────────────────────────────────────────────────┐
│                    ESP32 / Simulator                     │
│         DHT11 · Soil Sensor · Relay · LCD                │
└────────────────────┬────────────────────────────────────┘
                     │ POST /api/sensor-data (every 10s)
                     │ GET  /api/command     (every 10s)
                     │ GET  /api/schedule    (every 60s)
                     ▼
┌─────────────────────────────────────────────────────────┐
│                   FastAPI Backend                        │
│              REST API  ·  SQLAlchemy ORM                 │
└────────────────────┬────────────────────────────────────┘
                     │
                     ▼
┌─────────────────────────────────────────────────────────┐
│                 PostgreSQL Database                      │
│    devices · sensor_readings · device_commands           │
│    pump_schedules                                        │
└────────────────────┬────────────────────────────────────┘
                     │ reads history daily at 17:00
                     ▼
┌─────────────────────────────────────────────────────────┐
│              XGBoost Scheduler Service                   │
│     Predicts → writes pump schedule → sends command      │
└─────────────────────────────────────────────────────────┘
                     │
                     ▼
┌─────────────────────────────────────────────────────────┐
│               Web Dashboard (HTML)                       │
│  Live sensors · Pump control · AI schedule · Reports     │
└─────────────────────────────────────────────────────────┘
```

---

## ✨ Features

- **Real-time monitoring** — temperature, humidity, soil moisture updated every 10 seconds
- **AI-driven scheduling** — XGBoost model analyzes daily sensor history and sets tomorrow's pump runtime automatically
- **Smart pump control** — pump runs for a fixed number of minutes at the start of each hour within a configurable active window
- **Manual override** — dashboard buttons always take priority over the AI schedule
- **Cold start handling** — rule-based logic runs for the first 7 days while the model builds up training data, then XGBoost takes over
- **Safety cutoff** — pump stops automatically after 30 seconds regardless of mode
- **Daily reports** — plain-text reports explain each AI decision with water conservation and cost context
- **Full audit trail** — every command and schedule stored in DB with timestamps
- **Offline fallback** — ESP32 falls back to threshold logic (ON < 30%, OFF > 70%) if server is unreachable
- **ESP32 simulator** — run and test the full system on a PC without physical hardware

---

## 🗂️ Project Structure

```
smart_irrigation/
├── app/
│   ├── app/
│   │   ├── database/
│   │   │   └── database.py          # SQLAlchemy engine & session
│   │   ├── schemas/
│   │   │   └── models.py            # DB models (Device, SensorReading, DeviceCommand, PumpSchedule)
│   │   ├── routers/
│   │   │   ├── company_core.py      # Core sensor & command endpoints
│   │   │   └── reports.py           # Report & schedule endpoints
│   │   ├── dependencies.py          # db_depends FastAPI dependency
│   │   ├── main.py                  # FastAPI app entry point
│   │   ├── irrigation_scheduler.py  # XGBoost daily scheduler service
│   │   ├── esp32_simulator.py       # PC-based ESP32 simulator
│   │   └── reports/                 # Auto-generated daily report files
│   └── .env                         # Environment variables
├── smart_irrigation.ino             # ESP32 Arduino firmware
├── dashboard.html                   # Web dashboard (single file, no build needed)
└── requirements.txt
```

---

## 🤖 How the AI Works

The scheduler runs every day at **17:00** and follows this pipeline:

```
1. Pull today's sensor readings from DB (00:00 → 17:00)
2. Extract 16 features:
   avg/min/max soil moisture, soil trend slope,
   avg/max temperature, avg humidity,
   pump ON ratio, pump switches,
   morning/midday/afternoon soil averages, reading count
3. Predict one of three labels:
   INCREASE  → soil too dry  → add 10 min/hr to tomorrow's schedule
   DECREASE  → soil too wet  → remove 10 min/hr (saves water & cost)
   MAINTAIN  → conditions OK → keep same schedule
4. Write PumpSchedule row to DB
5. ESP32 fetches schedule and follows it automatically
```

**Cold start:** Days 1–6 use rule-based labeling. From day 7, XGBoost trains on the accumulated history and takes over.

---

## 🛠️ Tech Stack

| Layer | Technology |
|---|---|
| Microcontroller | ESP32 (Arduino C++) |
| Backend | Python 3.11, FastAPI, SQLAlchemy |
| Database | PostgreSQL |
| Machine Learning | XGBoost, scikit-learn, pandas, numpy |
| Frontend | HTML5, CSS3, Vanilla JavaScript |
| Communication | REST API over HTTP / JSON |

---

## ⚙️ Setup & Installation

### Prerequisites
- Python 3.11+
- PostgreSQL 18
- Node.js (optional, for future frontend tooling)

### 1. Clone the repository
```bash
git clone https://github.com/YOUR_USERNAME/smart-irrigation.git
cd smart-irrigation
```

### 2. Install dependencies
```bash
pip install -r requirements.txt
```

### 3. Configure environment
Create a `.env` file inside `smart_irrigation/app/`:
```env
DATABASE_URL   = postgresql://postgres:YOUR_PASSWORD@localhost:5432/YOUR_DB
API_SERVER_URL = http://localhost:8000
DEVICE_ID      = ESP32_001
DECISION_TIME  = 17:00
SCHEDULE_FROM  = 06:00
SCHEDULE_UNTIL = 20:00
```

### 4. Create the database tables
```bash
cd smart_irrigation/app
python -c "from app.database.database import engine; from app.schemas.models import Base; Base.metadata.create_all(bind=engine); print('Tables created!')"
```

### 5. Run the system

Open **3 terminals**:

**Terminal 1 — FastAPI server**
```bash
cd smart_irrigation/app
python -m uvicorn app.main:app --reload
```

**Terminal 2 — ESP32 Simulator**
```bash
cd smart_irrigation/app/app
python esp32_simulator.py
```

**Terminal 3 — AI Scheduler** (run after simulator has some data)
```bash
cd smart_irrigation/app/app
python irrigation_scheduler.py --now
```

Then open `dashboard.html` in your browser and set the server to `http://localhost:8000`.

---

## 📡 API Endpoints

| Method | Endpoint | Description |
|--------|----------|-------------|
| `POST` | `/api/sensor-data` | Receive sensor reading from ESP32 |
| `GET`  | `/api/sensor-data/{device_id}` | Get latest sensor snapshot |
| `GET`  | `/api/command/{device_id}` | Poll for pending command (consumed once) |
| `POST` | `/api/command` | Queue a manual command |
| `GET`  | `/api/schedule/{device_id}/today` | Get today's AI pump schedule |
| `GET`  | `/api/schedule/{device_id}/history` | Get all past schedules |
| `GET`  | `/api/report/{device_id}/today` | Get today's analysis report |
| `GET`  | `/api/report/{device_id}/decision` | Get latest AI decision from DB |
| `GET`  | `/api/report/{device_id}/history` | List all available report dates |

---

## 🔧 ESP32 Hardware

| Component | Pin |
|---|---|
| DHT11 (Temp & Humidity) | GPIO 4 |
| Soil Moisture Sensor (Analog) | GPIO 34 |
| Water Pump Relay | GPIO 26 |
| LCD I2C SDA | GPIO 21 |
| LCD I2C SCL | GPIO 22 |

**Libraries required (Arduino Library Manager):**
- DHT sensor library (Adafruit)
- Adafruit Unified Sensor
- LiquidCrystal_I2C
- ArduinoJson

---

## 📊 Database Schema

```
devices            sensor_readings         device_commands
───────────        ───────────────         ───────────────
id (UUID)    ←──  device_fk (UUID)   ←──  device_fk (UUID)
device_id          temperature              command
name               humidity                 status
location           soil_moisture            created_at
is_active          pump_active              delivered_at
created_at         auto_mode
                   recorded_at
                                       pump_schedules
                                       ──────────────
                                       device_fk (UUID)
                                       schedule_date
                                       minutes_per_hour
                                       active_from
                                       active_until
                                       prediction
                                       model_version
```

---

## 📄 License

MIT License — feel free to use, modify, and distribute.

---

## 👤 Author

Built by **Mohammed** — IoT + AI irrigation automation project.
