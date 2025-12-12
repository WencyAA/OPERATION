import { useEffect, useState } from "react";
import "./Alert.css";


export default function AlertController({ payloadToAlerts }) {
  const [queue, setQueue] = useState([]);     
  const [active, setActive] = useState(null); //be sure it wokrk
  // queue: [{title: string, message?: string}]
  // active: {title: string, message?: string} | null
  //be sure usesatetate is used correctly

  //if there are no active alert, show the next one in the queue
  useEffect(() => {
    if (!active && queue.length > 0) {
      setActive(queue[0]);
      setQueue((q) => q.slice(1));
    }
  }, [queue, active]);

  // unknow payload
  //cheack documentation for payload structure
  //is this right?
  useEffect(() => {
    function defaultPayloadToAlerts(payload) {
      const out = [];
      if (payload?.residueDetected) out.push("chip or stain detected");
      if (payload?.utensilCountMismatch || payload?.utensilCountOk === false) out.push("utensil count mismatch");
      return out;
    }

    //hopefully 
    window.robotPush = (payload) => {
      const msgs = (payloadToAlerts || defaultPayloadToAlerts)(payload);
      if (Array.isArray(msgs) && msgs.length) {
        setQueue((q) => [...q, ...msgs.map((t) => ({ title: t }))]);
      }
    };

    return () => { delete window.robotPush; };
  }, [payloadToAlerts]);

  if (!active) return null;

  return (
    <div className="modal-overlay" role="dialog" aria-modal="true">
      <div className="modal">
        <h2 className="modal-title">{active.title}</h2>
        <button className="modal-button" onClick={() => setActive(null)}>
         Got it
        </button>
      </div>
    </div>
  );
}