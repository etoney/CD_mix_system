// Adds Overlord to the Claude app's MCP servers (claude_desktop_config.json), as this user.
// Keeps every other server and setting, keeps any env settings an older Overlord entry had,
// and saves a copy of the file first. Usage: osascript -l JavaScript connect-claude.js <command>
ObjC.import('Foundation');
function run(argv) {
  const cmd = argv[0];
  const fm = $.NSFileManager.defaultManager;
  const dir = $.NSHomeDirectory().js + '/Library/Application Support/Claude';
  const path = dir + '/claude_desktop_config.json';
  fm.createDirectoryAtPathWithIntermediateDirectoriesAttributesError($(dir), true, $(), $());
  let cfg = {};
  if (fm.fileExistsAtPath($(path))) {
    const text = $.NSString.stringWithContentsOfFileEncodingError($(path), $.NSUTF8StringEncoding, $()).js || '';
    if (text.trim()) {
      try { cfg = JSON.parse(text); }
      catch (e) { return 'SKIPPED: claude_desktop_config.json is not valid JSON, so it was left alone'; }
    }
    const backup = path + '.before-mix-system';
    if (!fm.fileExistsAtPath($(backup)))
      $(text).writeToFileAtomicallyEncodingError($(backup), true, $.NSUTF8StringEncoding, $());
  }
  if (typeof cfg !== 'object' || cfg === null || Array.isArray(cfg)) cfg = {};
  if (typeof cfg.mcpServers !== 'object' || cfg.mcpServers === null) cfg.mcpServers = {};
  const old = cfg.mcpServers.overlord || {};
  const entry = { command: cmd, args: [] };
  if (old.env && typeof old.env === 'object' && Object.keys(old.env).length) entry.env = old.env;
  const was = old.command ? (old.command + ' ' + (old.args || []).join(' ')).trim() : '';
  cfg.mcpServers.overlord = entry;
  $(JSON.stringify(cfg, null, 2) + '\n').writeToFileAtomicallyEncodingError($(path), true, $.NSUTF8StringEncoding, $());
  return was ? 'Overlord entry updated (was: ' + was + ')' : 'Overlord entry added';
}
