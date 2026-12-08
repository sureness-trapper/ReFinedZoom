(function () {
  "use strict";

  const nodesElement = document.getElementById("nodes");
  const statusElement = document.getElementById("status");
  const selectionElement = document.getElementById("selection");
  const countElement = document.getElementById("count");
  const filterElement = document.getElementById("filter");
  const testButton = document.getElementById("test");
  const restoreButton = document.getElementById("restore");
  const rotationInputs = [
    document.getElementById("pitch"),
    document.getElementById("yaw"),
    document.getElementById("roll")
  ];
  let nodes = [];
  let selected = -1;
  let testActive = false;

  function sendAction(action) {
    if (typeof window.nodeAction === "function") {
      window.nodeAction(action);
    }
  }

  function sendRotationAction(action) {
    const values = rotationInputs.map(function (input) {
      return input.valueAsNumber;
    });
    if (values.some(function (value, index) {
      return !Number.isFinite(value) || value < -180 || value > 180 ||
        !rotationInputs[index].validity.valid;
    })) {
      statusElement.textContent = "Enter pitch, yaw, and roll between -180 and 180 degrees.";
      return;
    }

    sendAction(action + ":" + values.join(","));
  }

  function renderNodes() {
    const filter = filterElement.value.trim().toLowerCase();
    while (nodesElement.firstChild) {
      nodesElement.removeChild(nodesElement.firstChild);
    }
    let visibleCount = 0;

    nodes.forEach(function (node) {
      if (filter && !node.path.toLowerCase().includes(filter)) {
        return;
      }

      visibleCount += 1;
      const row = document.createElement("div");
      row.className = "node" + (node.id === selected ? " selected" : "");
      row.setAttribute("role", "listitem");

      const selectButton = document.createElement("button");
      selectButton.type = "button";
      selectButton.textContent = node.id === selected ? "Selected" : "Select";
      selectButton.addEventListener("click", function () {
        selected = node.id;
        selectionElement.textContent = node.path;
        testButton.disabled = false;
        restoreButton.disabled = false;
        renderNodes();
        sendAction("select:" + node.id);
      });

      const depth = document.createElement("span");
      depth.className = "node-depth";
      depth.textContent = "L" + node.depth;

      const path = document.createElement("span");
      path.className = "node-path";
      path.textContent = node.path;

      row.appendChild(selectButton);
      row.appendChild(depth);
      row.appendChild(path);
      nodesElement.appendChild(row);
    });

    countElement.textContent = visibleCount + " of " + nodes.length + " nodes";
  }

  window.setNodes = function (payload) {
    try {
      const data = JSON.parse(payload);
      nodes = Array.isArray(data.nodes) ? data.nodes : [];
      selected = Number.isInteger(data.selected) ? data.selected : -1;
      testActive = data.testActive === true;
      const current = nodes.find(function (node) {
        return node.id === selected;
      });
      selectionElement.textContent = current ? current.path : "No node selected";
      testButton.disabled = !current;
      restoreButton.disabled = !testActive;
      renderNodes();
    } catch (error) {
      statusElement.textContent = "Could not read scene node data: " + error.message;
    }
  };

  window.setStatus = function (message) {
    statusElement.textContent = message;
  };

  document.getElementById("scan").addEventListener("click", function () {
    sendAction("scan");
  });
  document.getElementById("test-inertia-helper").addEventListener("click", function () {
    sendRotationAction("test-inertia-helper");
  });
  testButton.addEventListener("click", function () {
    sendRotationAction("test");
  });
  restoreButton.addEventListener("click", function () {
    sendAction("restore");
  });
  document.getElementById("close").addEventListener("click", function () {
    sendAction("close");
  });
  filterElement.addEventListener("input", renderNodes);
})();
