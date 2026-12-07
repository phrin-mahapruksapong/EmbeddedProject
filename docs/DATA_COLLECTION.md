# Collecting real training data

The model in `gateway/model_weights.h` starts out trained on mock data. The final model
must be trained and tested on **your own kitchen recordings**.

## Setup
* Node 1 MLX90614 aimed at the pot (short distance; BAA version has a ~90° field of view).
  Electronics on the counter, away from the flame. Gateway in the kitchen with the PIR
  seeing where the cook stands.
* Laptop connected to the gateway by USB. Run:
  `python3 tools/serial_logger.py --port <port> --name <scenario>_<nn>`
* Type short notes while recording (`left kitchen`, `water gone`, `turned off`) – they get
  the elapsed second and make labelling easy.

## Sessions to record

| Scenario | Who is present | Target | Label |
|---|---|---|---|
| Normal cooking: boil, fry, stir-fry | someone at the stove | ≥ 60 min total | SAFE |
| Stove off / kitchen in use | anyone | ≥ 30 min | SAFE |
| Simmer / boil, nobody near the PIR | nobody (see below) | ≥ 40 min | SAFE first 10 min, then WATCH |
| Boil-dry, nobody near the PIR | nobody (see below) | 3–5 runs | DANGER from the start of the steep rise |
| Frying with the person present when temperature is high | someone | some | SAFE (hard negative) |

"Nobody present" = the PIR does not see anyone. **A person still supervises the stove the
whole time** – cover the PIR or stand outside its view.

## Boil-dry safety (mandatory)
* Old small pot, 100–200 ml of water, window open, never with oil.
* A member stands next to the stove the whole time.
* Turn the gas off as soon as the pan reading passes ~150 °C or any smoke appears.
  The model only needs the plateau + the start of the rise.

## Labelling
1. Read the notes file and the temperature curve (any spreadsheet).
2. Write `<file>.labels` with `start_s,end_s,LABEL` lines (see `tools/label_session.py`).
3. `python3 tools/label_session.py ml/data/raw/<file>.csv ml/data/raw/<file>.labels`

## Train and check
```
python3 tools/train_starter_model.py ml/data/sessions --out gateway/model_weights.h --tag "real v1"
bash tests/run_host_test.sh ../ml/data/sessions                                        # macOS / Linux (path is relative to tests/)
powershell -ExecutionPolicy Bypass -File tests\run_host_test.ps1 ..\ml\data\sessions   # Windows PowerShell
```
* The split is by session (20% held out). Report the printed confusion matrix and
  precision/recall per class. DANGER recall is the number that matters most.
* Record each model version + its scores in `ml/README.md` for the report.
* Make a real replay curve for the demo:
  `python3 tools/make_replay_header.py ml/data/sessions/<boildry>.csv --start <s> --end <e>`
