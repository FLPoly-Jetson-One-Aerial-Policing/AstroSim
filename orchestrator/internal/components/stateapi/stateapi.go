// Package stateapi defines the state API component: the container built from
// stateapi-container/ that holds the simulation settings and tells the other
// parts when they change.
package stateapi

import (
	"encoding/json"
	"fmt"
	"net/http"
	"strconv"
	"time"

	"github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/orchestrator/internal/component"
	"github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/orchestrator/internal/health"
	apitypes "github.com/FLPoly-Jetson-One-Aerial-Policing/AstroSim/orchestrator/internal/stateapi"
)

const (
	// ID is the component ID, also its network alias.
	ID = "state"
	// Port is the TCP port the state API is served on.
	Port = 8767
	// Image is the state API image reference.
	Image = "astrosim-state"
)

// Definition returns the state API component.
func Definition() component.Definition {
	return component.Definition{
		ID:          ID,
		DisplayName: "State API",
		Description: "Holds the simulation settings and passes changes to the other parts.",
		Image:       Image,
		BuildHint:   "{runtime} build -t astrosim-state -f stateapi-container/Dockerfile .",
		Ports:       []component.PortSpec{{Name: "api", Proto: "tcp", Port: Port}},
		// No restart group and no dependencies: the state API restarts alone.
		Probe: func(sc component.StackContext) health.Probe {
			return &health.HTTPGet{
				URL:      "http://" + sc.ProbeAddr(Port) + "/v1/health",
				Classify: Classify,
			}
		},
		Env:                Env,
		ReadyTimeout:       30 * time.Second,
		LivenessTimeout:    5 * time.Second,
		StopTimeout:        3 * time.Second,
		PermanentExitCodes: []int{2},
	}
}

// Env is the container environment. In bridge mode the container keeps its default bind
// address, because the published port is already limited to the stack's publish address. A
// host-network container has no published port, so it is told to bind the address the rest
// of the stack reaches it on (sc.ServiceHost, loopback in host mode). The orchestrator's
// health probe and the other components use that address, so binding anything else, such as
// the publish address, would stop the component from ever becoming ready.
//
// In host mode the state API therefore listens on loopback only. It is an unauthenticated
// control port (authorisation is #95). A display on another machine needs bridge mode with
// --publish-addr.
func Env(sc component.StackContext) map[string]string {
	if sc.NetworkMode != component.NetworkHost {
		return nil
	}
	return map[string]string{"ASTROSIM_STATEAPI_BIND": sc.ServiceHost(ID)}
}

// healthBody is the part of the GET /v1/health response the orchestrator reads.
type healthBody struct {
	OK       *bool   `json:"ok"`
	Protocol *string `json:"protocol"`
	Revision *uint64 `json:"revision"`
}

// Classify is the health.HTTPGet Classify function for GET /v1/health.
// Healthy means the server says it is ok and speaks a protocol major this
// orchestrator understands.
func Classify(status int, body []byte) (health.Observation, bool) {
	var b healthBody
	if err := json.Unmarshal(body, &b); err != nil || b.OK == nil || b.Protocol == nil || b.Revision == nil {
		return health.Observation{}, false
	}
	major, ok := apitypes.ProtocolMajorOf(*b.Protocol)
	if !ok {
		return health.Observation{}, false
	}
	compatible := major == apitypes.ProtocolMajor
	protocol := *b.Protocol
	if !compatible {
		protocol += fmt.Sprintf(" (incompatible, expected %d.x)", apitypes.ProtocolMajor)
	}
	return health.Observation{
		Healthy: status == http.StatusOK && *b.OK && compatible,
		Facts: []health.Fact{
			{Key: "revision", Label: "Revision", Value: strconv.FormatUint(*b.Revision, 10)},
			{Key: "protocol", Label: "Protocol", Value: protocol},
		},
	}, true
}
