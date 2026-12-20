-- name: Крестики-нолики
-- description: Игра с собеседником прямо в чате, если у него тоже Zengram. Начать: меню чата (⋮) → «Крестики-нолики».
-- version: 1.0
-- author: Zengram

-- Ходы уходят обычными сообщениями, которые начинаются с PREFIX.
-- В Zengram с этим плагином они скрыты из ленты, вместо них окно с доской.
-- Без Zengram собеседник увидит их как текст.

local PREFIX = "🎮 XO "
local EMPTY = "........."
local LINES = {
	{ 1, 2, 3 }, { 4, 5, 6 }, { 7, 8, 9 },
	{ 1, 4, 7 }, { 2, 5, 8 }, { 3, 6, 9 },
	{ 1, 5, 9 }, { 3, 5, 7 },
}
local MARKS = { X = "✕", O = "◯" }

zengram.hide_prefix(PREFIX)

local games = {} -- "account:chat" -> игра
local boards = {} -- "account:chat" -> открытое окно

local function key(account, chat)
	return account .. ":" .. chat
end

local function save(k, g)
	zengram.set("game:" .. k, table.concat({
		g.id, g.me, g.board, g.turn, g.chat, g.account, g.name,
	}, "|"))
end

local function load(k)
	if games[k] then
		return games[k]
	end
	local saved = zengram.get("game:" .. k)
	if type(saved) ~= "string" then
		return nil
	end
	local id, me, board, turn, chat, account, name =
		saved:match("^([^|]*)|([^|]*)|([^|]*)|([^|]*)|([^|]*)|([^|]*)|(.*)$")
	if not id then
		return nil
	end
	games[k] = {
		id = id,
		me = me,
		board = board,
		turn = turn,
		chat = math.tointeger(tonumber(chat)),
		account = math.tointeger(tonumber(account)),
		name = name,
	}
	return games[k]
end

local function other(mark)
	return mark == "X" and "O" or "X"
end

local function at(board, i)
	return board:sub(i, i)
end

-- Возвращает победителя ("X" или "O") и его линию, "draw" или nil.
local function result(board)
	for _, line in ipairs(LINES) do
		local a = at(board, line[1])
		if a ~= "." and a == at(board, line[2]) and a == at(board, line[3]) then
			return a, line
		end
	end
	if not board:find(".", 1, true) then
		return "draw"
	end
	return nil
end

local function status(g)
	local winner = result(g.board)
	if winner == "draw" then
		return "Ничья."
	elseif winner == g.me then
		return "Вы победили! 🎉"
	elseif winner then
		return "Победил соперник."
	elseif g.turn == g.me then
		return "Ваш ход (" .. MARKS[g.me] .. ")."
	end
	return "Ход соперника, ждём…"
end

local function spec(g)
	local cells = {}
	for i = 1, 9 do
		cells[i] = MARKS[at(g.board, i)] or ""
	end
	local _, line = result(g.board)
	return {
		title = "Крестики-нолики · " .. g.name,
		rows = 3,
		cols = 3,
		cells = cells,
		marked = line or {},
		status = status(g),
	}
end

local function render(k)
	local g = load(k)
	if g and boards[k] then
		zengram.grid_update(boards[k], spec(g))
	end
end

local function place(k, g, i, mark)
	g.board = g.board:sub(1, i - 1) .. mark .. g.board:sub(i + 1)
	g.turn = other(mark)
	save(k, g)
	render(k)
end

local show

local function new_game(account, chat, name)
	local k = key(account, chat)
	local id = string.format("%04x", math.random(0, 0xffff))
	local sent = zengram.send(chat,
		PREFIX .. id .. " new · приглашаю сыграть в крестики-нолики (нужен Zengram)",
		{ account = account })
	if not sent then
		zengram.toast("Не получилось отправить приглашение, попробуйте ещё раз.")
		return
	end
	games[k] = {
		id = id,
		me = "X",
		board = EMPTY,
		turn = "X",
		chat = chat,
		account = account,
		name = name,
	}
	save(k, games[k])
	render(k)
end

local function click(k, row, col)
	local g = load(k)
	if not g or result(g.board) or g.turn ~= g.me then
		return
	end
	local i = (row - 1) * 3 + col
	if at(g.board, i) ~= "." then
		return
	end
	local sent = zengram.send(g.chat,
		PREFIX .. g.id .. " " .. i .. " · ход в клетку " .. i,
		{ account = g.account })
	if not sent then
		zengram.toast("Ход не отправлен, попробуйте через секунду.")
		return
	end
	place(k, g, i, g.me)
end

show = function(k)
	local g = load(k)
	if not g or boards[k] then
		return
	end
	local s = spec(g)
	s.on_click = function(row, col)
		click(k, row, col)
	end
	s.on_close = function()
		boards[k] = nil
	end
	s.buttons = {
		{
			label = "Новая игра",
			on_click = function()
				local g = load(k)
				if g then
					new_game(g.account, g.chat, g.name)
				end
			end,
		},
	}
	boards[k] = zengram.grid(s)
end

zengram.chat_menu("Крестики-нолики", function(chat)
	if chat.type == "channel" then
		zengram.toast("В канале играть не получится.")
		return
	end
	local k = key(chat.account, chat.id)
	if not load(k) then
		new_game(chat.account, chat.id, chat.name)
	end
	show(k)
end)

zengram.on("message", function(msg)
	if msg.out or msg.text:sub(1, #PREFIX) ~= PREFIX then
		return
	end
	local id, action = msg.text:sub(#PREFIX + 1):match("^(%x+) (%w+)")
	if not id then
		return
	end
	local k = key(msg.account, msg.chat)
	if action == "new" then
		games[k] = {
			id = id,
			me = "O",
			board = EMPTY,
			turn = "X",
			chat = msg.chat,
			account = msg.account,
			name = msg.chat_name,
		}
		save(k, games[k])
		if boards[k] then
			render(k)
		else
			zengram.toast(msg.sender_name
				.. " зовёт сыграть в крестики-нолики: меню чата → «Крестики-нолики».")
		end
		return
	end
	local i = math.tointeger(tonumber(action))
	local g = load(k)
	if not i or i < 1 or i > 9 or not g or g.id ~= id then
		return
	end
	local mark = other(g.me)
	if g.turn ~= mark or at(g.board, i) ~= "." or result(g.board) then
		return
	end
	place(k, g, i, mark)
	if not boards[k] then
		zengram.toast(g.name .. ": " .. status(g) .. " Откройте меню чата → «Крестики-нолики».")
	end
end)
