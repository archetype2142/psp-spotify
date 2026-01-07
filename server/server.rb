#!/usr/bin/env ruby
require 'webrick'
require 'webrick/https'
require 'pathname'
require 'cgi'
require_relative 'spotify_sync'

# ===== CONFIG =====
PORT = (ENV['PORT'] || 3005).to_i
MUSIC_DIR = Pathname.new((ENV['MUSIC_DIR'] || File.join(Dir.pwd, 'music')))
AUTH_TOKEN = ENV['AUTH_TOKEN']

# ===== VALIDATE =====
unless MUSIC_DIR.directory?
  STDERR.puts "Music directory not found: #{MUSIC_DIR}"
  exit 1
end

SpotifySync.load_token(MUSIC_DIR)

server = WEBrick::HTTPServer.new(
  Port: PORT,
  BindAddress: '0.0.0.0',
  Logger: WEBrick::Log.new($stderr, WEBrick::Log::INFO),
  AccessLog: [[$stderr, WEBrick::AccessLog::COMMON_LOG_FORMAT]]
)

def authorized?(req)
  token = req.query['token'] if req.query
  return true if AUTH_TOKEN.nil? || AUTH_TOKEN.strip.empty?
  token == AUTH_TOKEN
end

# ===== LIST AND FILES =====
server.mount_proc '/list.txt' do |req, res|
  unless authorized?(req)
    res.status = 401
    res['Content-Type'] = 'text/plain'
    res.body = "Unauthorized\n"
    next
  end
  # Recursively list actual files and return relative paths under MUSIC_DIR
  pattern = File.join(MUSIC_DIR.to_s, '**', '*.{mp3,ogg,wav}')
  files = Dir.glob(pattern, File::FNM_CASEFOLD).select { |p| File.file?(p) }
  rels = files.map { |p| Pathname.new(p).relative_path_from(MUSIC_DIR).to_s }.sort
  res['Content-Type'] = 'text/plain; charset=utf-8'
  res.body = rels.join("\n") + ("\n" unless rels.empty?)
end

server.mount_proc '/files' do |req, res|
  unless authorized?(req)
    res.status = 401
    res['Content-Type'] = 'text/plain'
    res.body = "Unauthorized\n"
    next
  end

  requested = req.path.sub(%r{^/files/?}, '')
  requested = CGI.unescape(requested)
  if requested.include?('..') || requested.start_with?('/')
    res.status = 400
    res.body = "Bad Request\n"
    next
  end

  file_path = MUSIC_DIR + requested
  unless file_path.file?
    res.status = 404
    res.body = "Not Found\n"
    next
  end

  res.status = 200
  ext = File.extname(file_path.to_s).downcase
  ct = case ext
       when '.mp3' then 'audio/mpeg'
       when '.ogg' then 'audio/ogg'
       when '.wav' then 'audio/wav'
       else 'application/octet-stream'
       end
  res['Content-Type'] = ct
  res['Content-Length'] = File.size(file_path).to_s
  res['Content-Disposition'] = "attachment; filename=\"#{File.basename(file_path)}\""

  File.open(file_path, 'rb') do |f|
    buffer = ''
    while f.read(16 * 1024, buffer)
      res.body << buffer
    end
  end
end

# ===== SPOTIFY =====
server.mount_proc '/spotify/login' do |req, res|
  if SpotifySync.token_present?
    res.body = "Already authorized. Visit /spotify/fetch to update library."
    next
  end
  SpotifySync.redirect_to_spotify_login(res)
end

server.mount_proc '/spotify/callback' do |req, res|
  SpotifySync.handle_callback(req, res, MUSIC_DIR)
end

# Button-triggered fetch
server.mount_proc '/spotify/fetch' do |req, res|
  unless SpotifySync.token_present?
    res.body = "Not authorized. Visit /spotify/login first."
    next
  end

  new_tracks = SpotifySync.fetch_library
  added = []

  new_tracks.each do |item|
    track = item['track']
    SpotifySync.download_track(track, MUSIC_DIR)
    added << "#{track['name']} - #{track['artists'].map{|a| a['name']}.join(', ')}"
  end

  res['Content-Type'] = 'application/json'
  res.body = {added: added, total_new: added.size}.to_json
end

# ===== INDEX =====
server.mount_proc '/' do |_req, res|
  files = Dir.children(MUSIC_DIR).select { |f| f =~ /\.(mp3|ogg|wav)$/i }.sort
  out = +"<html><head><meta charset='utf-8'><title>PSP Music Server</title></head><body>"
  out << "<h2>PSP Music Server</h2>"
  out << "<p>List URL: <code>/list.txt</code></p>"
  out << "<p>Files served under <code>/files/&lt;name&gt;</code></p>"
  out << "<p>Spotify: <a href='/spotify/login'>Login</a> | <a href='/spotify/fetch'>Fetch Library</a></p>"
  out << "<ul>"
  files.each do |f|
    out << "<li><a href=\"/files/#{CGI.escape(f)}\">#{f}</a> (#{(File.size(MUSIC_DIR + f)/1024.0).round(1)} KB)</li>"
  end
  out << "</ul></body></html>"
  res['Content-Type'] = 'text/html; charset=utf-8'
  res.body = out
end

trap 'INT' do
  puts "\nShutting down..."
  server.shutdown
end

puts "PSP Music Server running"
puts "Music dir: #{MUSIC_DIR}"
puts "Port: #{PORT}"
puts "List URL: http://<your-ip>:#{PORT}/list.txt"
puts "Files served at http://<your-ip>:#{PORT}/files/<filename>"
puts "Spotify OAuth login: /spotify/login"
puts "Fetch library manually: /spotify/fetch"

server.start
