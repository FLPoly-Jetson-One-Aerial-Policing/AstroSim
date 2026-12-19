// Package stateapi holds the Go types of the AstroSim state API, generated from
// shared/stateapi/schema/kinds.toml. The orchestrator uses them to decode and validate the
// settings and change requests it exchanges with the state API.
package stateapi

//go:generate python3 -I ../../../shared/stateapi/codegen/generate.py --schema ../../../shared/stateapi/schema/kinds.toml --go-out kinds_gen.go
