class_name ContentCopy
extends RefCounted
## Test helper: copies content into a user:// folder that is wiped first, so
## folders left by another branch's test run (weapons/, cards/ ...) never leak
## into this run's content.


## Deletes `dir` and everything under it (no-op when it does not exist).
static func wipe(dir: String) -> void:
	if not DirAccess.dir_exists_absolute(dir):
		return
	for file_name: String in DirAccess.get_files_at(dir):
		DirAccess.remove_absolute(dir.path_join(file_name))
	for sub: String in DirAccess.get_directories_at(dir):
		wipe(dir.path_join(sub))
	DirAccess.remove_absolute(dir)


## Wipes `to`, then copies every file and folder of `from` into it.
static func fresh_copy(from: String, to: String) -> void:
	wipe(to)
	_copy(from, to)


static func _copy(from: String, to: String) -> void:
	DirAccess.make_dir_recursive_absolute(to)
	for file_name: String in DirAccess.get_files_at(from):
		var out: FileAccess = FileAccess.open(to.path_join(file_name), FileAccess.WRITE)
		out.store_string(FileAccess.get_file_as_string(from.path_join(file_name)))
		out.close()
	for dir_name: String in DirAccess.get_directories_at(from):
		_copy(from.path_join(dir_name), to.path_join(dir_name))
