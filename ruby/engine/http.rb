# The web, from a game: requests to web services and to your own backend. The frame never waits:
# the block gets the answer a moment later, on the game's own thread.
#
#   HTTP.get("https://api.example.com/news") { |response| @news = response.json if response.ok? }
#   HTTP.post("https://api.example.com/scores", json: { points: 120 },
#             headers: { "Authorization" => "Bearer #{token}" }) do |response|
#     Debug.warn("scores: #{response.error || response.status}") unless response.ok?
#   end
#
# Addresses are https:// (the server's certificate is checked against the system's), or http://
# to this machine or the local network. An answer is at most 8 MB (once decompressed: gzip and
# deflate answers come decompressed), 16 requests may be on their way at once, and each gives up
# after 15 seconds unless timeout: says otherwise (at most 120). Up to 10 redirects are followed
# (redirects: says how many, a whole number up to 50; redirects: false follows none and gives the
# redirect itself), never from https:// to http://, and Authorization and Cookie headers
# stay with the origin they were given to; response.url says where the answer came from.
# cookies: { "session" => "7" } sends those cookies, and response.set_cookies gives each
# Set-Cookie the answer carried (a redirect's own included), as its own text with its attributes,
# for the game to keep and send back with cookies: on a later request. Within one request a
# cookie a redirect sets travels on to where the redirect sends it, heeding its Path, Domain,
# Secure and expiry; between requests the engine keeps no cookie jar and stores none. When a
# level is loaded, the blocks of requests still on their way are not called (the
# requests still go out); when the game ends, those requests are given up.
module HTTP
  DEFAULT_TIMEOUT = 15.0   # seconds
  DEFAULT_REDIRECTS = 10   # followed when redirects: is true, as it is by default
  MOST_REDIRECTS = 50      # the most redirects: may say
  SUCCESS = (200..299)     # the statuses ok? stands for
  CONTENT_TYPE = "Content-Type".freeze
  JSON_TYPE = "application/json".freeze
  COOKIE = "Cookie".freeze
  # What a cookie's name may hold besides letters and digits (a token, as a header's name).
  COOKIE_NAME_SYMBOLS = "!#$%&'*+-.^_`|~".freeze

  # What came back. With no answer at all (no connection, a timeout, an untrusted certificate)
  # status is 0 and error says why.
  class Response
    attr_reader :status, :headers, :body, :error, :url, :set_cookies

    def initialize(status, headers, body, error, url: nil, set_cookies: [])
      @status = status
      @headers = headers   # names in lower case: response.headers["content-type"]
      @body = body
      @error = error
      @url = url           # where the answer came from, once redirects were followed
      @set_cookies = set_cookies   # each Set-Cookie as it came, in order (headers joins them)
    end

    # The server answered, with a 2xx status.
    def ok? = error.nil? && SUCCESS.cover?(status)

    # The body read as JSON; nil when it is not JSON. Hash keys come as symbols when the game's
    # scripts use that symbol (response.json[:name]), and as strings otherwise.
    def json = @json ||= HTTP.__parse_json(body)
  end

  @waiting = {}

  class << self
    # redirects: false gives the block a redirect's own answer (its status and Location) instead
    # of following it; a whole number follows that many (0 as false).
    def get(url, headers: {}, cookies: {}, timeout: DEFAULT_TIMEOUT, redirects: true, &)
      request(:get, url, headers: headers, cookies: cookies, timeout: timeout, redirects: redirects, &)
    end

    def delete(url, headers: {}, cookies: {}, timeout: DEFAULT_TIMEOUT, redirects: true, &)
      request(:delete, url, headers: headers, cookies: cookies, timeout: timeout, redirects: redirects, &)
    end

    # json: sends a value as JSON (a hash, an array...); body: sends a text as it is.
    def post(url, json: nil, body: nil, headers: {}, cookies: {}, timeout: DEFAULT_TIMEOUT, redirects: true, &)
      request(:post, url,
              json: json, body: body, headers: headers, cookies: cookies, timeout: timeout,
              redirects: redirects, &)
    end

    def put(url, json: nil, body: nil, headers: {}, cookies: {}, timeout: DEFAULT_TIMEOUT, redirects: true, &)
      request(:put, url,
              json: json, body: body, headers: headers, cookies: cookies, timeout: timeout,
              redirects: redirects, &)
    end

    def patch(url, json: nil, body: nil, headers: {}, cookies: {}, timeout: DEFAULT_TIMEOUT, redirects: true, &)
      request(:patch, url,
              json: json, body: body, headers: headers, cookies: cookies, timeout: timeout,
              redirects: redirects, &)
    end

    # Any of them by its method's name. The request's number (what is waiting for it).
    def request(verb, url, json: nil, body: nil, headers: {}, cookies: {}, timeout: DEFAULT_TIMEOUT,
                redirects: true, &block)
      raise ArgumentError, "HTTP: give json: or body:, not both" unless json.nil? || body.nil?

      headers = with_cookies(texts(headers), cookies)
      body = encode(json, headers) unless json.nil?
      id = __start(verb.to_s.upcase, url.to_s, headers, body.to_s, timeout.to_f, redirects_followed(redirects))
      @waiting[id] = block if block
      id
    end

    # Called by the engine with the answer to request `id`: its status, headers, body, error, url
    # and the Set-Cookie headers it carried.
    def __answer(id, *answer)
      status, headers, body, error, url, set_cookies = answer
      @waiting.delete(id)&.call(Response.new(status, headers, body, error, url: url, set_cookies: set_cookies || []))
    end

    # Called by the engine when a level is loaded: the blocks waiting belonged to the old one.
    def __scene_reset = @waiting = {}

    private

    # How many redirects redirects: says to follow: true the usual 10, false none, a whole
    # number that many. Anything else is refused here, before anything is sent.
    def redirects_followed(redirects)
      return DEFAULT_REDIRECTS if redirects == true
      return 0 if redirects == false
      return redirects if redirects.is_a?(Integer) && redirects.between?(0, MOST_REDIRECTS)

      raise ArgumentError, "HTTP: redirects is true, false or a whole number from 0 to #{MOST_REDIRECTS}"
    end

    def texts(headers) = headers.each_with_object({}) { |(name, value), all| all[name.to_s] = value.to_s }

    # The headers with cookies: as their one Cookie header. A Cookie header of the game's own and
    # cookies: together would leave which cookies go unclear, so one of them only.
    def with_cookies(headers, cookies)
      return headers if cookies.empty?

      raise ArgumentError, "HTTP: give cookies: or a Cookie header, not both" if cookie_header?(headers)

      headers[COOKIE] = cookies.map { |name, value| cookie_pair(name.to_s, value.to_s) }.join("; ")
      headers
    end

    def cookie_header?(headers) = headers.keys.any? { |name| name.downcase == COOKIE.downcase }

    # One cookie as it travels, name=value: a name that is no token, or a value holding ; (which
    # would smuggle another cookie in) or a line break (which would smuggle a header in), is
    # refused here, before anything is sent.
    def cookie_pair(name, value)
      raise ArgumentError, "HTTP: a cookie's name is one word of letters, digits and - (no spaces)" \
        unless cookie_name?(name)
      raise ArgumentError, "HTTP: a cookie's value holds no ; or line break" unless cookie_value?(value)

      "#{name}=#{value}"
    end

    def cookie_name?(name) = !name.empty? && name.bytes.all? { |byte| cookie_name_byte?(byte) }

    def cookie_name_byte?(byte)
      byte.between?("0".ord, "9".ord) || byte.between?("A".ord, "Z".ord) ||
        byte.between?("a".ord, "z".ord) || COOKIE_NAME_SYMBOLS.bytes.include?(byte)
    end

    # No ; and no byte that ends a line or a text: the rest goes as it was given.
    def cookie_value?(value) = value.bytes.none? { |byte| byte < 32 || byte == 127 || byte == ";".ord }

    def encode(json, headers)
      headers[CONTENT_TYPE] = JSON_TYPE unless headers.keys.any? { |name| name.downcase == CONTENT_TYPE.downcase }
      __json(json)
    end
  end
end
