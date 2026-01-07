# spotify_sync.rb
require 'net/http'
require 'uri'
require 'json'
require 'fileutils'

module SpotifySync
  TOKEN_FILE = 'spotify_token.json'
  SPOTIFY_CLIENT_ID     = ENV['SPOTIFY_CLIENT_ID'] 
  SPOTIFY_CLIENT_SECRET = ENV['SPOTIFY_CLIENT_SECRET'] 
  SPOTIFY_REDIRECT_URI  = ENV['SPOTIFY_REDIRECT_URI'] 

  @@token = nil

  def self.load_token(music_dir)
    token_path = File.join(music_dir, TOKEN_FILE)
    if File.exist?(token_path)
      @@token = JSON.parse(File.read(token_path))
    end
  end

  def self.token_present?
    !!@@token
  end

  def self.redirect_to_spotify_login(res)
    state = "pspapp"
    url = URI("https://accounts.spotify.com/authorize")
    url.query = URI.encode_www_form({
      client_id: SPOTIFY_CLIENT_ID,
      response_type: "code",
      redirect_uri: SPOTIFY_REDIRECT_URI,
      scope: "user-library-read",
      state: state
    })
    res.status = 302
    res['Location'] = url.to_s
  end

  def self.handle_callback(req, res, music_dir)
    code = req.query['code']
    state = req.query['state']

    uri = URI("https://accounts.spotify.com/api/token")
    res_http = Net::HTTP.post_form(uri, {
      grant_type: 'authorization_code',
      code: code,
      redirect_uri: SPOTIFY_REDIRECT_URI,
      client_id: SPOTIFY_CLIENT_ID,
      client_secret: SPOTIFY_CLIENT_SECRET
    })
    token_data = JSON.parse(res_http.body)
    @@token = token_data
    File.write(File.join(music_dir, TOKEN_FILE), token_data.to_json)

    res.body = "Spotify authorized. You can now visit <a href='/spotify/fetch'>/spotify/fetch</a> to download tracks."
  end

  def self.fetch_library
    return [] unless token_present?
    uri = URI("https://api.spotify.com/v1/me/tracks?limit=50")
    req = Net::HTTP::Get.new(uri)
    req['Authorization'] = "Bearer #{@@token['access_token']}"
    res_http = Net::HTTP.start(uri.hostname, uri.port, use_ssl: true) do |http|
      http.request(req)
    end
    data = JSON.parse(res_http.body)
    data['items'] || []
  end

  # Download track using spotDL
  def self.download_track(track, music_dir)
    name = "#{track['name']} - #{track['artists'].map{|a| a['name']}.join(', ')}.mp3"
    path = File.join(music_dir, name)
    return if File.exist?(path)

    query = "#{track['artists'].map{|a| a['name']}.join(', ')} - #{track['name']}"
    puts "[Spotify] Downloading #{query}"
    # spotdl sometimes creates a folder when given a full path as output.
    # Prefer outputting into the directory and then normalizing the result.
    system("spotdl '#{query}' --output '#{music_dir}'")

    # Normalize result: if a directory named like the target (without extension) exists
    # and contains the actual file, move it up to the desired path.
    folder_like_file = File.join(music_dir, name)
    if File.directory?(folder_like_file)
      candidates = Dir.glob(File.join(folder_like_file, '*.mp3'))
      if candidates.size == 1
        File.rename(candidates.first, path) rescue nil
      end
      begin
        Dir.rmdir(folder_like_file)
      rescue StandardError
        # ignore if not empty
      end
    end

    # If spotdl placed file directly in music_dir with a slightly different naming,
    # try to find the most recent mp3 and rename to the desired path.
    unless File.exist?(path)
      latest = Dir.glob(File.join(music_dir, '*.mp3')).max_by { |f| File.mtime(f) } rescue nil
      if latest && (Time.now - File.mtime(latest) < 300) # within last 5 minutes
        begin
          File.rename(latest, path)
        rescue StandardError
          # leave as-is
        end
      end
    end
  end
end
