-- post.lua

local thread_counter = 0

function setup(thread)
    thread_counter = thread_counter + 1
    thread:set("id", thread_counter)
end

function init(args)
    -- Seed uniquely per thread
    math.randomseed(os.time() + id * 1000)
end

request = function()
    local rand_id = math.random(1, 1000000)

    local body = string.format('{"id": %d}', rand_id)
    local headers = { ["Content-Type"] = "application/json" }
    return wrk.format("POST", "http://localhost:8080", headers, body)
end
