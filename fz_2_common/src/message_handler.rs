use std::io::{Read, Write};
use std::net::{Ipv4Addr, TcpListener, TcpStream};
use std::sync::Arc;
use std::sync::atomic::{AtomicBool, Ordering};
use anyhow::{anyhow, Context};
use tracing::{error, info};
use bitcode::{Decode, Encode};
use crossbeam_channel::{bounded, Receiver, select, Sender};

// Should change between versions to prevent connecting with different version.
// Use different codes for client and server so that an "echo like"
// server/client won't pass the check.
const SERVER_ID_CODE: &'static [u8] = b"FineZoom2#55dfa9f2-c3dc-444f-950a-348e788ffa6f";
const CLIENT_ID_CODE: &'static [u8] = b"FineZoom2#951bd1cf-9e72-460b-a7d7-89920db8ca22";

pub struct MessageHandler<Out, In> {
    out_msg_sender: Sender<Out>,
    in_msg_receiver: Receiver<In>,
    active_connection: Arc<AtomicBool>,
    terminated: Arc<AtomicBool>,
}

enum SpawnType {
    Server(TcpListener),
    Client(u16)
}

impl<Out, In> MessageHandler<Out, In> where Out: Encode + Send + 'static, In: Decode + Send + 'static {
    pub fn spawn_server(port: u16, terminate_on_error: bool, on_update: impl Fn() + Send + Sync + 'static) -> anyhow::Result<Self> {
        let listener = TcpListener::bind((Ipv4Addr::LOCALHOST, port))?;
        Ok(Self::spawn_inner(SpawnType::Server(listener), terminate_on_error, on_update))
    }

    pub fn spawn_client(port: u16, terminate_on_error: bool, on_update: impl Fn() + Send + Sync + 'static) -> Self {
        Self::spawn_inner(SpawnType::Client(port), terminate_on_error, on_update)
    }

    fn spawn_inner(ty: SpawnType, terminate_on_error: bool, on_update: impl Fn() + Send + Sync + 'static) -> Self {

        let (out_msg_sender, out_msg_receiver) = bounded(100);
        let (in_msg_sender, in_msg_receiver) = bounded(100);
        let (write_stream_sender, write_stream_receiver) = bounded(0);
        let active_connection = Arc::new(AtomicBool::new(false));
        let terminated = Arc::new(AtomicBool::new(false));

        // listen & read thread
        std::thread::spawn({
            let active_connection = active_connection.clone();
            let terminated = terminated.clone();
            move || {
                loop {
                    if let Err(e) = Self::read_inner(&ty, &write_stream_sender, &in_msg_sender, &active_connection, &on_update) {
                        error!("{e:?}");
                    }
                    active_connection.store(false, Ordering::Release);
                    on_update();
                    if terminate_on_error {
                        break;
                    }
                }
                terminated.store(true, Ordering::Release);
                on_update();
            }
        });

        // write thread
        std::thread::spawn(move || {
            loop {
                if let Err(e) = Self::write_inner(&write_stream_receiver, &out_msg_receiver) {
                    error!("{e:?}");
                }
                if terminate_on_error {
                    break;
                }
            }
        });

        Self {
            out_msg_sender,
            in_msg_receiver,
            active_connection,
            terminated,
        }
    }

    fn read_inner(ty: &SpawnType, write_stream_sender: &Sender<TcpStream>, in_msg_sender: &Sender<In>, active_connection: &AtomicBool, on_update: &impl Fn()) -> anyhow::Result<()> {
        let (mut stream, write_code, read_code) = match ty {
            SpawnType::Server(listener) => {
                let stream = listener.accept()?.0;
                (stream, SERVER_ID_CODE, CLIENT_ID_CODE)
            }
            SpawnType::Client(port) => {
                let stream = TcpStream::connect((Ipv4Addr::LOCALHOST, *port))?;
                (stream, CLIENT_ID_CODE, SERVER_ID_CODE)
            }
        };

        {
            info!("Starting Authentication");
            // Valid the stream by writing and expecting to read back the correct ID_CODE
            stream.write_all(write_code).context("Error authenticating")?;
            info!("Wrote code");
            let mut read_buffer = vec![0u8; read_code.len()];
            stream.read_exact(&mut read_buffer).context("Error authenticating")?;
            info!("Read back code");
            if read_code != &read_buffer[..] {
                return Err(anyhow!("Remote connection failed to authenticate"));
            }
            info!("Authentication passed");
        }

        write_stream_sender.send(stream.try_clone()?)?;
        let mut read_stream = stream;

        // We now are accepting messages to send
        active_connection.store(true, Ordering::Relaxed);
        on_update();

        loop {
            let mut message_len_bytes = [0u8; std::mem::size_of::<usize>()];
            read_stream.read_exact(&mut message_len_bytes)?;
            let mut message_buffer = vec![0u8; usize::from_be_bytes(message_len_bytes)];
            read_stream.read_exact(&mut message_buffer)?;
            let in_msg = bitcode::decode::<In>(&message_buffer[..])?;
            in_msg_sender.send(in_msg).map_err(|_| anyhow!("Unable to send In message"))?;
            on_update();
        }
    }

    fn write_inner(write_stream_receiver: &Receiver<TcpStream>, out_msg_receiver: &Receiver<Out>) -> anyhow::Result<()> {
        let mut write_stream = write_stream_receiver.recv()?;

        loop {
            select! {
                recv(out_msg_receiver) -> msg => {
                    let out_msg = msg?;
                    let message_bytes = bitcode::encode(&out_msg)?;
                    let message_len_bytes = message_bytes.len().to_be_bytes();
                    write_stream.write_all(&message_len_bytes)?;
                    write_stream.write_all(&message_bytes)?;
                },
                recv(write_stream_receiver) -> msg => {
                    write_stream = msg?;
                }
            }
        }
    }

    pub fn connection_active(&self) -> bool {
        self.active_connection.load(Ordering::Acquire)
    }

    pub fn terminated(&self) -> bool {
        self.terminated.load(Ordering::Acquire)
    }

    pub fn lossy_send(&self, message: Out) -> bool {
        if self.connection_active() {
            self.out_msg_sender.try_send(message).is_ok()
        } else {
            false
        }
    }

    pub fn try_recv(&self) -> Option<In> {
        self.in_msg_receiver.try_recv().ok()
    }
}