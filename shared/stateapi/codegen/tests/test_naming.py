from astrosim_stateapi_codegen.naming import camel, kind_ident, kind_pascal, pascal


def test_camel() -> None:
    assert camel("wind_speed_mps") == "windSpeedMps"
    assert camel("id") == "id"


def test_pascal() -> None:
    assert pascal("wind_speed_mps") == "WindSpeedMps"


def test_kind_names() -> None:
    assert kind_ident("map.set") == "map_set"
    assert kind_pascal("map.set") == "MapSet"
    assert kind_pascal("state.reload") == "StateReload"
