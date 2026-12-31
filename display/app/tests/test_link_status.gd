extends GutTest
## The words the link status shows.


func test_text_when_connected() -> void:
	assert_eq(LinkStatus.text_for(true), "Connected")


func test_text_when_not_connected() -> void:
	assert_eq(LinkStatus.text_for(false), "Waiting for simulator")
