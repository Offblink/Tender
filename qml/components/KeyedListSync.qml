pragma Singleton
import QtQuick

// Keyed incremental ListModel sync: drop stale rows, insert new rows, move
// reordered rows and update changed fields in place, so delegates are reused
// and ListView move/displaced transitions animate instead of rebuilding.
//
//   KeyedListSync.sync(dayModel, selectedEntries, "entryId",
//                      function(e) { return { entryId: e.id, title: e.title, ... } })
QtObject {
    function sync(model, items, key, mapRow) {
        var target = items || []
        var rows = []
        var wanted = {}
        for (var i = 0; i < target.length; ++i) {
            var row = mapRow ? mapRow(target[i], i) : target[i]
            rows.push(row)
            wanted[row[key]] = true
        }

        for (var j = model.count - 1; j >= 0; --j) {
            if (!wanted[model.get(j)[key]])
                model.remove(j)
        }

        for (var t = 0; t < rows.length; ++t) {
            var r = rows[t]
            var found = -1
            for (var m = t; m < model.count; ++m) {
                if (model.get(m)[key] === r[key]) {
                    found = m
                    break
                }
            }
            if (found < 0) {
                model.insert(t, r)
                continue
            }
            if (found !== t)
                model.move(found, t, 1)
            var current = model.get(t)
            for (var prop in r) {
                if (current[prop] !== r[prop])
                    model.setProperty(t, prop, r[prop])
            }
        }

        while (model.count > rows.length)
            model.remove(model.count - 1)
    }
}
