package stateapi

import (
	"encoding/json"
	"errors"
	"fmt"
	"math"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

const testdataDir = "../../../shared/stateapi/testdata"

type envelope struct {
	Kind    string          `json:"kind"`
	Payload json.RawMessage `json:"payload"`
}

func readGolden(t *testing.T, name string) []byte {
	t.Helper()
	data, err := os.ReadFile(filepath.Join(testdataDir, name))
	if err != nil {
		t.Fatal(err)
	}
	return data
}

func decodeGolden(t *testing.T, name string) Change {
	t.Helper()
	var env envelope
	if err := json.Unmarshal(readGolden(t, name), &env); err != nil {
		t.Fatal(err)
	}
	change, err := DecodeChange(env.Kind, env.Payload)
	if err != nil {
		t.Fatalf("%s: %v", name, err)
	}
	if change.Kind() != env.Kind {
		t.Fatalf("%s: Kind() = %q, want %q", name, change.Kind(), env.Kind)
	}
	return change
}

func TestDecodeChangeGoldenRequests(t *testing.T) {
	files, err := filepath.Glob(filepath.Join(testdataDir, "request.*.json"))
	if err != nil || len(files) < 3 {
		t.Fatalf("golden request files = %v, %v; want at least the 3 checked below", files, err)
	}
	for _, file := range files {
		decodeGolden(t, filepath.Base(file))
	}

	got, ok := decodeGolden(t, "request.map.set.json").(MapSet)
	if !ok || got.Value != (MapSettings{ID: "campus"}) {
		t.Errorf("map.set = %#v", got)
	}
	weather, ok := decodeGolden(t, "request.weather.set.json").(WeatherSet)
	want := WeatherSettings{WindSpeedMps: 7.5, WindFromDeg: 270, GustSpeedMps: 12}
	if !ok || weather.Value != want {
		t.Errorf("weather.set = %#v, want %#v", weather, want)
	}
	if _, ok := decodeGolden(t, "request.state.reload.json").(StateReload); !ok {
		t.Error("state.reload did not decode to StateReload")
	}
}

func TestDecodeSettingsGoldenSnapshot(t *testing.T) {
	var snapshot struct {
		Protocol   string          `json:"protocol"`
		SchemaHash string          `json:"schemaHash"`
		Settings   json.RawMessage `json:"settings"`
	}
	if err := json.Unmarshal(readGolden(t, "snapshot.json"), &snapshot); err != nil {
		t.Fatal(err)
	}
	if snapshot.Protocol != Protocol || snapshot.SchemaHash != SchemaHash {
		t.Errorf("snapshot is %s/%s, generated code is %s/%s",
			snapshot.Protocol, snapshot.SchemaHash, Protocol, SchemaHash)
	}
	if want := fmt.Sprintf("%d.%d", ProtocolMajor, ProtocolMinor); Protocol != want {
		t.Errorf("Protocol = %q, want %q", Protocol, want)
	}
	settings, err := DecodeSettings(snapshot.Settings)
	if err != nil {
		t.Fatal(err)
	}
	// Only the sections this test knows by name: the guide adds sections without editing it.
	if settings.Map != (MapSettings{ID: "default"}) || settings.Weather != (WeatherSettings{}) {
		t.Errorf("settings = %#v, want the defaults", settings)
	}
	out, err := json.Marshal(settings)
	if err != nil {
		t.Fatal(err)
	}
	if again, err := DecodeSettings(out); err != nil || again != settings {
		t.Errorf("round trip = %#v, %v", again, err)
	}
}

func TestDecodeChangeErrors(t *testing.T) {
	const weatherOK = `"windSpeedMps":1,"windFromDeg":2,"gustSpeedMps":3`
	tests := []struct {
		name, kind, payload, want string
	}{
		{"unknown field", "map.set", `{"id":"a","extra":1}`, "unknown field extra"},
		{"missing field", "map.set", `{}`, "id: missing"},
		{"missing weather field", "weather.set", `{"windSpeedMps":1,"windFromDeg":2}`, "gustSpeedMps: missing"},
		{"above maximum", "weather.set", `{"windSpeedMps":61,"windFromDeg":2,"gustSpeedMps":3}`,
			"windSpeedMps: 61 is above the maximum 60"},
		{"below minimum", "weather.set", `{"windSpeedMps":-0.5,"windFromDeg":2,"gustSpeedMps":3}`,
			"windSpeedMps: -0.5 is below the minimum 0"},
		{"every violation is listed", "weather.set", `{"windSpeedMps":61,"windFromDeg":-1,"gustSpeedMps":3}`,
			"windSpeedMps: 61 is above the maximum 60; windFromDeg: -1 is below the minimum 0"},
		{"wrong type", "weather.set", `{"windSpeedMps":"fast","windFromDeg":2,"gustSpeedMps":3}`,
			"windSpeedMps: must be a number"},
		{"null field", "map.set", `{"id":null}`, "id: must be a string"},
		{"pattern", "map.set", `{"id":"Not Allowed"}`, "id: does not match the pattern ^[a-z0-9_-]+$"},
		{"too long", "map.set", `{"id":"` + strings.Repeat("a", 65) + `"}`, "id: longer than 64 bytes"},
		{"non-ASCII is not matched", "map.set", `{"id":"café"}`, "id: does not match the pattern ^[a-z0-9_-]+$"},
		{"not an object", "map.set", `[]`, "payload must be an object"},
		{"null payload", "weather.set", `null`, "payload must be an object"},
		{"trailing data", "map.set", `{"id":"a"} {}`, "unexpected data after the JSON value"},
		{"trailing garbage", "map.set", `{"id":"a"}x`, "unexpected data after the JSON value"},
		{"empty", "map.set", ``, "invalid JSON"},
		{"reload with a member", "state.reload", `{"a":1}`, "state.reload takes an empty object"},
		{"reload not an object", "state.reload", `[]`, "state.reload takes an empty object"},
		{"unknown kind", "nope.set", `{}`, "unknown kind: nope.set"},
	}
	for _, tc := range tests {
		t.Run(tc.name, func(t *testing.T) {
			change, err := DecodeChange(tc.kind, []byte(tc.payload))
			if err == nil {
				t.Fatalf("decoded %#v, want error %q", change, tc.want)
			}
			if !strings.Contains(err.Error(), tc.want) {
				t.Errorf("error = %q, want it to contain %q", err, tc.want)
			}
			if change != nil {
				t.Errorf("change = %#v, want nil on error", change)
			}
		})
	}
	if _, err := DecodeChange("nope", []byte(`{}`)); !errors.Is(err, ErrUnknownKind) {
		t.Errorf("unknown kind error = %v, want ErrUnknownKind", err)
	}
	if _, err := DecodeChange("weather.set", []byte(`{`+weatherOK+`}`)); err != nil {
		t.Errorf("valid weather.set: %v", err)
	}
	if _, err := DecodeChange("state.reload", []byte(` {} `)); err != nil {
		t.Errorf("state.reload with whitespace: %v", err)
	}
}

// goldenSettings returns the golden snapshot's settings as a generic map to mutate, so these tests keep
// working when a section is added to the schema.
func goldenSettings(t *testing.T) map[string]any {
	t.Helper()
	var snapshot struct {
		Settings map[string]any `json:"settings"`
	}
	if err := json.Unmarshal(readGolden(t, "snapshot.json"), &snapshot); err != nil {
		t.Fatal(err)
	}
	return snapshot.Settings
}

func TestDecodeSettingsErrors(t *testing.T) {
	section := func(s map[string]any, name string) map[string]any { return s[name].(map[string]any) }
	tests := []struct {
		name   string
		mutate func(map[string]any)
		suffix string
		want   string
	}{
		{"unknown section", func(s map[string]any) { s["x"] = map[string]any{} }, "", "unknown field x"},
		{"missing section", func(s map[string]any) { delete(s, "weather") }, "", "weather: missing"},
		{"section not an object", func(s map[string]any) { s["map"] = 1 }, "", "map: payload must be an object"},
		{"unknown field in a section", func(s map[string]any) { section(s, "map")["x"] = 1 }, "", "map: unknown field x"},
		{"invalid value", func(s map[string]any) { section(s, "weather")["windSpeedMps"] = 99 }, "",
			"weather: windSpeedMps: 99 is above the maximum 60"},
		{"trailing data", func(map[string]any) {}, " 1", "unexpected data"},
	}
	for _, tc := range tests {
		t.Run(tc.name, func(t *testing.T) {
			settings := goldenSettings(t)
			tc.mutate(settings)
			data, err := json.Marshal(settings)
			if err != nil {
				t.Fatal(err)
			}
			_, err = DecodeSettings(append(data, tc.suffix...))
			if err == nil || !strings.Contains(err.Error(), tc.want) {
				t.Errorf("error = %v, want it to contain %q", err, tc.want)
			}
		})
	}
	if _, err := DecodeSettings([]byte(`[]`)); err == nil || !strings.Contains(err.Error(), "settings must be an object") {
		t.Errorf("not an object: error = %v", err)
	}
}

func TestValidateRejectsNonFiniteFloats(t *testing.T) {
	for name, value := range map[string]float64{"NaN": math.NaN(), "+Inf": math.Inf(1), "-Inf": math.Inf(-1)} {
		err := WeatherSettings{WindSpeedMps: value}.Validate()
		if err == nil || err.Error() != "windSpeedMps: not a finite number" {
			t.Errorf("%s: error = %v", name, err)
		}
	}
	if err := (WeatherSettings{}).Validate(); err != nil {
		t.Errorf("zero weather: %v", err)
	}
	if err := (MapSettings{}).Validate(); err == nil {
		t.Error("an empty map id must not match the pattern")
	}
}

// The numbers in messages are formatted like the C++ ostream with setprecision(15).
func TestMessageNumberFormat(t *testing.T) {
	tests := map[float64]string{
		75:                  "75",
		60.5:                "60.5",
		-0.5:                "-0.5",
		0.1 + 0.2:           "0.3",
		1e21:                "1e+21",
		123456789012345678:  "1.23456789012346e+17",
		1.0 / 3.0:           "0.333333333333333",
		0.00001:             "1e-05",
		math.MaxFloat64 / 2: "8.98846567431158e+307",
	}
	for value, want := range tests {
		if got := formatFloat(value); got != want {
			t.Errorf("formatFloat(%v) = %q, want %q", value, got, want)
		}
		if value >= 0 && value <= 60 {
			continue // in range: Validate has nothing to print
		}
		err := WeatherSettings{WindSpeedMps: value}.Validate()
		if err == nil || !strings.HasPrefix(err.Error(), "windSpeedMps: "+want+" is ") {
			t.Errorf("Validate(%v) = %v", value, err)
		}
	}
}

func TestDispatch(t *testing.T) {
	var calls []string
	var gotMeta Meta
	handlers := Handlers{
		OnMapSet: func(c MapSet, m Meta) {
			calls = append(calls, "map:"+c.Value.ID)
			gotMeta = m
		},
		OnWeatherSet: func(c WeatherSet, _ Meta) {
			calls = append(calls, "weather")
			_ = c
		},
		OnStateReload: func(StateReload, Meta) { calls = append(calls, "reload") },
	}
	meta := Meta{Revision: 9, Source: "test"}
	for _, change := range []Change{MapSet{Value: MapSettings{ID: "x"}}, WeatherSet{}, StateReload{}} {
		if !handlers.Dispatch(change, meta) {
			t.Errorf("Dispatch(%T) = false", change)
		}
	}
	if got := strings.Join(calls, ","); got != "map:x,weather,reload" {
		t.Errorf("calls = %s", got)
	}
	if gotMeta != meta {
		t.Errorf("meta = %#v, want %#v", gotMeta, meta)
	}
	if (Handlers{}).Dispatch(MapSet{}, meta) || (Handlers{}).Dispatch(StateReload{}, meta) {
		t.Error("a nil handler must report false")
	}
	if handlers.Dispatch(nil, meta) {
		t.Error("a nil change must report false")
	}
}
