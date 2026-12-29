import QtQuick

// A part of the window that the first frame does not need, in a file of its own. The window calls
// preload() once it is on screen: the file is read and compiled in the background, so the part opens
// without a delay and still fits an open window after a package update. The part itself is only
// created when it is first used.
QtObject {
    id: root

    required property url source
    property Item parent: null
    property var properties: ({})

    // Null until the first use.
    property QtObject item: null
    readonly property bool opened: item?.opened ?? false

    property Component component: null
    property var waiting: []

    signal created(QtObject item)

    function preload() {
        if (component)
            return;
        component = Qt.createComponent(source, Component.Asynchronous);
        if (component.status !== Component.Loading)
            settle();
        else
            component.statusChanged.connect(settle);
    }

    function settle() {
        if (component.status === Component.Loading)
            return;
        if (component.status === Component.Error) {
            console.error("Failed to load a part of the window:", component.errorString());
            waiting = [];
            return;
        }
        const calls = waiting;
        waiting = [];
        for (const call of calls)
            call(component);
    }

    // Calls `then` with the component, right away unless it is still being compiled.
    function withComponent(then) {
        preload();
        if (component.status === Component.Ready)
            then(component);
        else if (component.status === Component.Loading)
            waiting.push(then);
    }

    // Calls `then` with the part, which is created if this is its first use.
    function use(then) {
        withComponent(() => {
            if (!item) {
                item = component.createObject(parent, properties);
                created(item);
            }
            then(item);
        });
    }
}
