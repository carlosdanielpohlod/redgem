# What a game's HTTP looks like from Ruby: requests that cannot go are refused at once, answers
# reach the block waiting for them, and JSON goes in and out. Real requests to real servers are
# tested in tests/integration/http_client_test.cpp; nothing here reaches beyond this machine.
class HttpTest < RedGemTest::Case
  NOBODY_THERE = "http://127.0.0.1:9/".freeze   # a port nothing listens on, on this machine
  OK = 200
  NOT_FOUND = 404
  NO_ANSWER = 0

  def setup = HTTP.__scene_reset

  def test_an_answer_reaches_the_block_that_waits_for_it
    got = nil
    id = HTTP.get(NOBODY_THERE) { |response| got = response }
    HTTP.__answer(id, OK, { "content-type" => "application/json" }, '{"top":[1,2]}', nil)
    assert got.ok?
    assert_equal OK, got.status
    assert_equal "application/json", got.headers["content-type"]
    assert_equal({ top: [1, 2] }, got.json)
  end

  def test_an_answer_says_where_it_came_from_after_redirects
    got = nil
    id = HTTP.get(NOBODY_THERE) { |response| got = response }
    HTTP.__answer(id, OK, {}, "{}", nil, "https://cdn.example.com/moved")
    assert_equal "https://cdn.example.com/moved", got.url
    assert_nil HTTP::Response.new(NO_ANSWER, {}, "", "too many requests").url
  end

  def test_an_answer_is_not_ok_with_an_error_status_or_none_at_all
    refute HTTP::Response.new(NOT_FOUND, {}, "", nil).ok?
    refute HTTP::Response.new(NO_ANSWER, {}, "", "no answer within 15 seconds").ok?
  end

  def test_a_body_that_is_not_json_reads_as_nil
    assert_nil HTTP::Response.new(OK, {}, "<html>", nil).json
    assert_nil HTTP::Response.new(OK, {}, "#{"[" * 100}#{"]" * 100}", nil).json
  end

  def test_unknown_keys_come_as_strings_so_answers_make_no_symbols
    json = HTTP::Response.new(OK, {}, '{"zq_never_used_key":1}', nil).json
    assert_equal({ "zq_never_used_key" => 1 }, json)
  end

  def test_json_goes_out_as_json_with_its_content_type
    assert_equal '{"player":"ana","points":120}', HTTP.__json({ player: "ana", points: 120 })
    assert_raises(ArgumentError) { HTTP.post(NOBODY_THERE, json: { a: 1 }, body: "both") }
  end

  def test_a_request_that_cannot_go_is_refused_at_once_with_the_reason
    error = assert_raises(ArgumentError) { HTTP.get("ftp://example.com/") }
    assert error.message.include?("https://"), error.message
    error = assert_raises(ArgumentError) { HTTP.get(NOBODY_THERE, headers: { "X-Evil" => "a\r\nb" }) }
    assert error.message.include?("line break"), error.message
    assert_raises(ArgumentError) { HTTP.get(NOBODY_THERE, timeout: 0) }
  end

  def test_the_set_cookies_of_an_answer_come_back_one_by_one
    got = nil
    id = HTTP.get(NOBODY_THERE, cookies: { "session" => "7", "theme" => "dark" }) { |response| got = response }
    HTTP.__answer(id, OK, {}, "", nil, nil,
                  ["session=7; Path=/; HttpOnly", "theme=dark; Expires=Wed, 21 Oct 2026 07:28:00 GMT"])
    assert_equal ["session=7; Path=/; HttpOnly", "theme=dark; Expires=Wed, 21 Oct 2026 07:28:00 GMT"],
                 got.set_cookies
    assert_equal [], HTTP::Response.new(OK, {}, "", nil).set_cookies
  end

  def test_a_cookie_that_would_break_its_header_is_refused_at_once
    error = assert_raises(ArgumentError) { HTTP.get(NOBODY_THERE, cookies: { "session" => "7\r\nX-Evil: 1" }) }
    assert error.message.include?("line break"), error.message
    assert_raises(ArgumentError) { HTTP.get(NOBODY_THERE, cookies: { "a b" => "1" }) }
    assert_raises(ArgumentError) { HTTP.get(NOBODY_THERE, cookies: { "" => "1" }) }
    assert_raises(ArgumentError) { HTTP.get(NOBODY_THERE, cookies: { "a" => "1; b=2" }) }
    assert_raises(ArgumentError) do
      HTTP.get(NOBODY_THERE, headers: { "cookie" => "a=1" }, cookies: { "b" => "2" })
    end
  end

  def test_redirects_says_how_many_to_follow_or_is_refused_at_once
    assert HTTP.get(NOBODY_THERE, redirects: 20)
    assert HTTP.get(NOBODY_THERE, redirects: 0)
    assert HTTP.get(NOBODY_THERE, redirects: true)
    error = assert_raises(ArgumentError) { HTTP.get(NOBODY_THERE, redirects: 51) }
    assert error.message.include?("redirects"), error.message
    assert_raises(ArgumentError) { HTTP.get(NOBODY_THERE, redirects: -1) }
    assert_raises(ArgumentError) { HTTP.get(NOBODY_THERE, redirects: 1.5) }
    assert_raises(ArgumentError) { HTTP.get(NOBODY_THERE, redirects: "3") }
    assert_raises(ArgumentError) { HTTP.get(NOBODY_THERE, redirects: nil) }
  end

  def test_blocks_of_a_level_that_was_replaced_are_not_called
    called = false
    id = HTTP.delete(NOBODY_THERE) { called = true }
    HTTP.__scene_reset
    HTTP.__answer(id, OK, {}, "", nil)
    refute called
  end

  def test_each_request_has_a_number_of_its_own
    ids = [HTTP.put(NOBODY_THERE, body: "x"), HTTP.patch(NOBODY_THERE, json: [1]),
           HTTP.get(NOBODY_THERE, redirects: false)]
    assert_equal 3, ids.uniq.size
  end
end
