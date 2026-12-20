package stateapi

import (
	"fmt"
	"net"
	"net/http"
	"reflect"
	"testing"
	"time"

	"github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/orchestrator/internal/component"
	"github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/orchestrator/internal/health"
	apitypes "github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/orchestrator/internal/stateapi"
)

func facts(o health.Observation) map[string]string {
	m := map[string]string{}
	for _, f := range o.Facts {
		m[f.Key] = f.Value
	}
	return m
}

func TestDefinition(t *testing.T) {
	d := Definition()
	if err := d.Validate(); err != nil {
		t.Fatal(err)
	}
	if d.ID != "state" || d.Image != "astrosim-state" || d.DisplayName != "State API" {
		t.Errorf("identity = %q %q %q", d.ID, d.Image, d.DisplayName)
	}
	if want := []component.PortSpec{{Name: "api", Proto: "tcp", Port: 8767}}; !reflect.DeepEqual(d.Ports, want) {
		t.Errorf("ports = %+v", d.Ports)
	}
	if d.RestartGroup != "" || len(d.DependsOn) != 0 {
		t.Errorf("group %q deps %v, want none", d.RestartGroup, d.DependsOn)
	}
	if d.ReadyTimeout != 30*time.Second || d.LivenessTimeout != 5*time.Second || d.StopTimeout != 3*time.Second {
		t.Errorf("timeouts = %v %v %v", d.ReadyTimeout, d.LivenessTimeout, d.StopTimeout)
	}
	if !reflect.DeepEqual(d.PermanentExitCodes, []int{2}) {
		t.Errorf("permanent exit codes = %v", d.PermanentExitCodes)
	}
	if d.BuildHint != "{runtime} build -t astrosim-state -f stateapi-container/Dockerfile ." {
		t.Errorf("build hint = %q", d.BuildHint)
	}
}

func TestProbeTargetsHealthEndpoint(t *testing.T) {
	p, ok := Definition().Probe(component.DefaultStackContext()).(*health.HTTPGet)
	if !ok {
		t.Fatal("probe is not an HTTPGet")
	}
	if p.URL != "http://127.0.0.1:8767/v1/health" || p.Classify == nil {
		t.Errorf("probe = %+v", p)
	}
}

func TestClassifyHealthy(t *testing.T) {
	o, ok := Classify(http.StatusOK, []byte(`{"ok":true,"protocol":"`+apitypes.Protocol+`","schemaHash":"x","epoch":"e","revision":7}`))
	if !ok || !o.Healthy {
		t.Fatalf("obs = %+v ok = %v", o, ok)
	}
	f := facts(o)
	if f["revision"] != "7" || f["protocol"] != apitypes.Protocol || len(o.Facts) != 2 {
		t.Errorf("facts = %+v", o.Facts)
	}
	if o.Facts[0].Label != "Revision" || o.Facts[1].Label != "Protocol" {
		t.Errorf("labels = %+v", o.Facts)
	}
}

func TestClassifyIncompatibleProtocol(t *testing.T) {
	other := fmt.Sprintf("%d.0", apitypes.ProtocolMajor+1)
	o, ok := Classify(http.StatusOK, []byte(`{"ok":true,"protocol":"`+other+`","revision":3}`))
	if !ok || o.Healthy {
		t.Fatalf("obs = %+v ok = %v", o, ok)
	}
	if got := facts(o)["protocol"]; got != other+fmt.Sprintf(" (incompatible, expected %d.x)", apitypes.ProtocolMajor) {
		t.Errorf("protocol fact = %q", got)
	}
}

func TestClassifyNotOKOrBadStatus(t *testing.T) {
	if o, ok := Classify(http.StatusOK, []byte(`{"ok":false,"protocol":"`+apitypes.Protocol+`","revision":1}`)); !ok || o.Healthy {
		t.Errorf("ok:false -> %+v %v", o, ok)
	}
	if o, ok := Classify(http.StatusInternalServerError, []byte(`{"ok":true,"protocol":"`+apitypes.Protocol+`","revision":1}`)); !ok || o.Healthy {
		t.Errorf("500 -> %+v %v", o, ok)
	}
}

func TestClassifyGarbage(t *testing.T) {
	for _, body := range []string{"", "not json", `[]`, `{"ok":true}`, `{"ok":true,"protocol":"x","revision":1}`, `{"ok":true,"protocol":"` + apitypes.Protocol + `","revision":-1}`} {
		if _, ok := Classify(http.StatusOK, []byte(body)); ok {
			t.Errorf("Classify(%q) ok = true", body)
		}
	}
}

func TestEnvBindsLoopbackInHostMode(t *testing.T) {
	d := Definition()
	if env := d.Env(component.DefaultStackContext()); len(env) != 0 {
		t.Errorf("bridge env = %v, want none", env)
	}
	host := component.DefaultStackContext()
	host.NetworkMode = component.NetworkHost
	want := map[string]string{"ASTROSIM_STATEAPI_BIND": "127.0.0.1"}
	if env := d.Env(host); !reflect.DeepEqual(env, want) {
		t.Errorf("host env = %v, want %v", env, want)
	}
	// The publish address is bridge-only. In host mode the stack reaches the component on
	// the probe host, so that is what it must bind, however the publish address is set.
	host.PublishAddr = "192.168.1.5"
	env := d.Env(host)
	if env["ASTROSIM_STATEAPI_BIND"] != "127.0.0.1" {
		t.Errorf("host env = %v, want loopback despite the publish address", env)
	}
	probeHost, _, err := net.SplitHostPort(host.ProbeAddr(Port))
	if err != nil {
		t.Fatal(err)
	}
	if env["ASTROSIM_STATEAPI_BIND"] != probeHost {
		t.Errorf("bind %q != probe host %q: the component would never become ready", env["ASTROSIM_STATEAPI_BIND"], probeHost)
	}
	bridge := component.DefaultStackContext()
	bridge.PublishAddr = "192.168.1.5"
	if env := d.Env(bridge); env != nil {
		t.Errorf("bridge env = %v, want nil", env)
	}
}
