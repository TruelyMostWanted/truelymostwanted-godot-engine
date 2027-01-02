extends RefCounted
## The same walk as the method Army in Main.cs, in GDScript.

var _sprites: PlacedSprites
var _ids: PackedInt32Array
var _positions: PackedVector2Array
var _speeds: PackedFloat32Array

func setup(sprites: PlacedSprites, ids: PackedInt32Array, positions: PackedVector2Array, speeds: PackedFloat32Array) -> void:
	_sprites = sprites
	_ids = ids
	_positions = positions
	_speeds = speeds

func step(delta: float, width: float) -> void:
	for i: int in _positions.size():
		var p: Vector2 = _positions[i]
		p.x += _speeds[i] * delta
		if p.x > width:
			p.x -= width
		_positions[i] = p
	_sprites.set_sprite_positions(_ids, _positions)
